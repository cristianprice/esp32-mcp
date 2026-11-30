/**
 * @file tools_wifi.c
 * @brief Wi-Fi tools: status, scan, configure (STA or AP, exclusive), forget.
 */
#include <string.h>
#include "cJSON.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "tools_internal.h"
#include "wifi_manager.h"

static const char *TAG = "tools_wifi";

#define SCAN_TIMEOUT_MS 15000
#define SCAN_MAX_APS 32
/** Lets the HTTP reply go out before the radio is reconfigured. */
#define APPLY_DELAY_MS 1000

/* Scan results are copied here by the callback (wifi task) and read by the
 * tool (cmd_queue worker). A generation counter drops results of a scan
 * whose tool call already timed out. */
static struct {
    SemaphoreHandle_t done;
    portMUX_TYPE lock;
    uint32_t gen;
    wifi_mgr_ap_info_t aps[SCAN_MAX_APS];
    size_t count;
    esp_err_t err;
} s_scan = {.lock = portMUX_INITIALIZER_UNLOCKED};

static const char *auth_name(wifi_auth_mode_t a)
{
    switch (a) {
    case WIFI_AUTH_OPEN: return "open";
    case WIFI_AUTH_WEP: return "wep";
    case WIFI_AUTH_WPA_PSK: return "wpa";
    case WIFI_AUTH_WPA2_PSK: return "wpa2";
    case WIFI_AUTH_WPA_WPA2_PSK: return "wpa/wpa2";
    case WIFI_AUTH_WPA3_PSK: return "wpa3";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "wpa2/wpa3";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "enterprise";
    default: return "other";
    }
}

static cJSON *status_json(void)
{
    wifi_mgr_status_t st;
    wifi_manager_get_status(&st);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "mode", wifi_manager_mode_name(st.mode));
    cJSON *sta = cJSON_AddObjectToObject(o, "station");
    cJSON_AddStringToObject(sta, "ssid", st.sta_ssid);
    cJSON_AddBoolToObject(sta, "connected", st.sta_connected);
    cJSON_AddBoolToObject(sta, "fallback_to_ap", st.sta_fallback);
    cJSON_AddStringToObject(sta, "ip", st.sta_ip);
    if (st.sta_connected) {
        cJSON_AddNumberToObject(sta, "rssi", st.sta_rssi);
    }
    cJSON_AddStringToObject(sta, "mac", st.sta_mac);
    cJSON *ap = cJSON_AddObjectToObject(o, "hotspot");
    cJSON_AddBoolToObject(ap, "active", st.ap_active);
    cJSON_AddStringToObject(ap, "ssid", st.ap_ssid);
    cJSON_AddStringToObject(ap, "ip", st.ap_ip);
    cJSON_AddStringToObject(ap, "mac", st.ap_mac);
    cJSON_AddNumberToObject(ap, "clients", st.ap_clients);
    return o;
}

static esp_err_t tool_wifi_status(const cJSON *args, mcp_result_t *res)
{
    (void)args;
    mcp_result_json(res, status_json());
    return ESP_OK;
}

static void on_scan_done(const wifi_mgr_ap_info_t *aps, size_t count, esp_err_t err, void *ctx)
{
    uint32_t gen = (uint32_t)(uintptr_t)ctx;
    size_t n = count < SCAN_MAX_APS ? count : SCAN_MAX_APS;
    taskENTER_CRITICAL(&s_scan.lock);
    bool current = gen == s_scan.gen;
    if (current) {
        memcpy(s_scan.aps, aps, n * sizeof(*aps));
        s_scan.count = n;
        s_scan.err = err;
    }
    taskEXIT_CRITICAL(&s_scan.lock);
    if (current) {
        xSemaphoreGive(s_scan.done);
    } else {
        ESP_LOGD(TAG, "stale scan result (gen %lu) dropped", (unsigned long)gen);
    }
}

static esp_err_t tool_wifi_scan(const cJSON *args, mcp_result_t *res)
{
    (void)args;
    if (!s_scan.done) {
        s_scan.done = xSemaphoreCreateBinary();
    }
    xSemaphoreTake(s_scan.done, 0);  /* clear a late give from a timed-out scan */
    taskENTER_CRITICAL(&s_scan.lock);
    uint32_t gen = ++s_scan.gen;
    taskEXIT_CRITICAL(&s_scan.lock);

    esp_err_t err = wifi_manager_scan(on_scan_done, (void *)(uintptr_t)gen);
    if (err == ESP_ERR_INVALID_STATE) {
        return mcp_result_error(res, "A scan is already in progress; retry in a few seconds.");
    }
    if (err != ESP_OK) {
        return err;
    }
    if (xSemaphoreTake(s_scan.done, pdMS_TO_TICKS(SCAN_TIMEOUT_MS)) != pdTRUE) {
        return mcp_result_error(res, "Scan timed out after %d ms", SCAN_TIMEOUT_MS);
    }
    if (s_scan.err != ESP_OK) {
        return mcp_result_error(res, "Scan failed: %s", esp_err_to_name(s_scan.err));
    }
    cJSON *o = cJSON_CreateObject();
    cJSON *arr = cJSON_AddArrayToObject(o, "networks");
    for (size_t i = 0; i < s_scan.count; i++) {
        const wifi_mgr_ap_info_t *ap = &s_scan.aps[i];
        cJSON *n = cJSON_CreateObject();
        cJSON_AddStringToObject(n, "ssid", ap->ssid);
        cJSON_AddNumberToObject(n, "rssi", ap->rssi);
        cJSON_AddNumberToObject(n, "channel", ap->channel);
        cJSON_AddStringToObject(n, "auth", auth_name(ap->auth));
        cJSON_AddItemToArray(arr, n);
    }
    ESP_LOGI(TAG, "wifi_scan: %u networks", (unsigned)s_scan.count);
    mcp_result_json(res, o);
    return ESP_OK;
}

/** Copies an optional string argument into a fixed field; false if too long. */
static bool copy_arg(const cJSON *args, const char *key, char *dst, size_t cap)
{
    const char *v = mcp_arg_str(args, key, NULL);
    if (!v) {
        return true;
    }
    if (strlen(v) >= cap) {
        return false;
    }
    strcpy(dst, v);
    return true;
}

static esp_err_t tool_wifi_configure(const cJSON *args, mcp_result_t *res)
{
    wifi_mgr_config_t cfg;
    wifi_manager_get_config(&cfg);

    const char *mode = mcp_arg_str(args, "mode", NULL);
    if (!mode) {
        return mcp_result_error(res, "'mode' is required: \"sta\" or \"ap\"");
    }
    if (strcmp(mode, "sta") == 0) {
        cfg.mode = WIFI_MGR_MODE_STA;
    } else if (strcmp(mode, "ap") == 0) {
        cfg.mode = WIFI_MGR_MODE_AP;
    } else {
        return mcp_result_error(res, "Invalid mode '%s': use \"sta\" or \"ap\"", mode);
    }
    /* A new SSID without a password means an open network, not the old password. */
    if (mcp_arg_str(args, "ssid", NULL) && !mcp_arg_str(args, "password", NULL)) {
        cfg.sta_pass[0] = '\0';
    }
    if (!copy_arg(args, "ssid", cfg.sta_ssid, sizeof(cfg.sta_ssid)) ||
        !copy_arg(args, "password", cfg.sta_pass, sizeof(cfg.sta_pass)) ||
        !copy_arg(args, "ap_ssid", cfg.ap_ssid, sizeof(cfg.ap_ssid)) ||
        !copy_arg(args, "ap_password", cfg.ap_pass, sizeof(cfg.ap_pass))) {
        return mcp_result_error(res, "SSID max %d chars, password max %d chars",
                                WIFI_MGR_SSID_MAX, WIFI_MGR_PASS_MAX);
    }
    bool persist = mcp_arg_bool(args, "persist", true);

    esp_err_t err = wifi_manager_configure(&cfg, persist, APPLY_DELAY_MS);
    if (err == ESP_ERR_INVALID_ARG) {
        return mcp_result_error(res,
                                "Invalid settings: station mode needs 'ssid'; hotspot needs "
                                "'ap_ssid' and an 'ap_password' of %d..%d characters",
                                WIFI_MGR_PASS_MIN, WIFI_MGR_PASS_MAX);
    }
    if (err != ESP_OK) {
        return err;
    }
    ESP_LOGI(TAG, "wifi_configure: mode %s ssid '%s' ap '%s' persist %d", mode, cfg.sta_ssid,
             cfg.ap_ssid, persist);
    if (cfg.mode == WIFI_MGR_MODE_STA) {
        mcp_result_text(res,
                        "Joining '%s' in %d ms%s. This connection will drop; the device gets a "
                        "new IP from that network (shown on its screen). If it cannot connect "
                        "within ~20 s it falls back to its hotspot '%s'.",
                        cfg.sta_ssid, APPLY_DELAY_MS, persist ? " (saved)" : "", cfg.ap_ssid);
    } else {
        mcp_result_text(res,
                        "Starting hotspot '%s' in %d ms%s. This connection will drop; join that "
                        "network and reach the device at 192.168.4.1.",
                        cfg.ap_ssid, APPLY_DELAY_MS, persist ? " (saved)" : "");
    }
    return ESP_OK;
}

static esp_err_t tool_wifi_forget(const cJSON *args, mcp_result_t *res)
{
    (void)args;
    esp_err_t err = wifi_manager_forget(APPLY_DELAY_MS);
    if (err != ESP_OK) {
        return err;
    }
    wifi_mgr_config_t cfg;
    wifi_manager_get_config(&cfg);
    mcp_result_text(res,
                    "Saved network forgotten. Switching to hotspot '%s' in %d ms; this "
                    "connection will drop.",
                    cfg.ap_ssid, APPLY_DELAY_MS);
    return ESP_OK;
}

static const mcp_tool_t TOOLS[] = {
    {
        .name = "wifi_status",
        .description = "Current Wi-Fi state: mode (sta or ap), joined network, IP, signal, "
                       "MAC addresses, hotspot name and connected clients.",
        .input_schema = "{\"type\":\"object\",\"properties\":{}}",
        .fn = tool_wifi_status,
    },
    {
        .name = "wifi_scan",
        .description = "Scans for nearby Wi-Fi networks (takes a few seconds). Returns SSID, "
                       "signal (dBm), channel and security of each.",
        .input_schema = "{\"type\":\"object\",\"properties\":{}}",
        .fn = tool_wifi_scan,
    },
    {
        .name = "wifi_configure",
        .description =
            "Switches Wi-Fi mode. 'sta' joins an existing network (ssid, password); 'ap' "
            "runs the device's own hotspot (ap_ssid, ap_password >= 8 chars). Modes are "
            "exclusive. WARNING: applied ~1 s after replying; the current connection drops "
            "and the device's address changes.",
        .input_schema =
            "{\"type\":\"object\",\"properties\":{"
            "\"mode\":{\"type\":\"string\",\"enum\":[\"sta\",\"ap\"]},"
            "\"ssid\":{\"type\":\"string\",\"description\":\"Network to join (sta)\"},"
            "\"password\":{\"type\":\"string\",\"description\":\"Omit for open networks\"},"
            "\"ap_ssid\":{\"type\":\"string\",\"description\":\"Hotspot name (ap)\"},"
            "\"ap_password\":{\"type\":\"string\",\"minLength\":8},"
            "\"persist\":{\"type\":\"boolean\",\"default\":true,"
            "\"description\":\"Save so it survives reboots\"}"
            "},\"required\":[\"mode\"]}",
        .fn = tool_wifi_configure,
    },
    {
        .name = "wifi_forget",
        .description = "Forgets the saved network and switches to the device hotspot. The "
                       "current connection drops.",
        .input_schema = "{\"type\":\"object\",\"properties\":{}}",
        .fn = tool_wifi_forget,
    },
};

esp_err_t tools_wifi_register(void)
{
    return tools_register_array(TOOLS, sizeof(TOOLS) / sizeof(TOOLS[0]));
}
