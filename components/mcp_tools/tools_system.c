/**
 * @file tools_system.c
 * @brief device_info: system information (chip, board, display, firmware, memory, network).
 */
#include <string.h>
#include "board_api.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_mac.h"
#include "esp_heap_caps.h"
#include "ui_engine.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "sdkconfig.h"
#include "tools_internal.h"
#include "wifi_manager.h"

static const char *TAG = "tools_sys";

static const char *reset_reason_name(esp_reset_reason_t r)
{
    switch (r) {
    case ESP_RST_POWERON: return "power_on";
    case ESP_RST_EXT: return "external";
    case ESP_RST_SW: return "software";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT: return "int_watchdog";
    case ESP_RST_TASK_WDT: return "task_watchdog";
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_DEEPSLEEP: return "deep_sleep";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_SDIO: return "sdio";
    default: return "unknown";
    }
}

static void add_chip(cJSON *o)
{
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    cJSON *c = cJSON_AddObjectToObject(o, "chip");
    cJSON_AddStringToObject(c, "model", CONFIG_IDF_TARGET);
    cJSON_AddNumberToObject(c, "revision", chip.revision);
    cJSON_AddNumberToObject(c, "cores", chip.cores);
    cJSON_AddNumberToObject(c, "cpu_mhz", CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ);
    cJSON *feat = cJSON_AddArrayToObject(c, "features");
    static const struct {
        uint32_t bit;
        const char *name;
    } FEATS[] = {
        {CHIP_FEATURE_WIFI_BGN, "wifi"}, {CHIP_FEATURE_BLE, "ble"}, {CHIP_FEATURE_BT, "bt"},
        {CHIP_FEATURE_IEEE802154, "802.15.4"}, {CHIP_FEATURE_EMB_FLASH, "embedded_flash"},
        {CHIP_FEATURE_EMB_PSRAM, "embedded_psram"},
    };
    for (size_t i = 0; i < sizeof(FEATS) / sizeof(FEATS[0]); i++) {
        if (chip.features & FEATS[i].bit) {
            cJSON_AddItemToArray(feat, cJSON_CreateString(FEATS[i].name));
        }
    }
    uint32_t flash = 0;
    if (esp_flash_get_size(NULL, &flash) == ESP_OK) {
        cJSON_AddNumberToObject(c, "flash_bytes", flash);
    }
    cJSON_AddNumberToObject(c, "psram_bytes", heap_caps_get_total_size(MALLOC_CAP_SPIRAM));
#if CONFIG_ESP_WIFI_REMOTE_ENABLED && defined(CONFIG_ESP_HOSTED_IDF_SLAVE_TARGET)
    /* Wi-Fi is provided by a co-processor (ESP-Hosted), not by this chip. */
    cJSON_AddStringToObject(c, "wifi_coprocessor", CONFIG_ESP_HOSTED_IDF_SLAVE_TARGET);
#endif
    uint8_t mac[6];
    if (esp_read_mac(mac, ESP_MAC_BASE) == ESP_OK) {
        char buf[18];
        snprintf(buf, sizeof(buf), "%02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2],
                 mac[3], mac[4], mac[5]);
        cJSON_AddStringToObject(c, "base_mac", buf);
    }
}

/** {total, used, free, min_free, largest_block} in bytes for heap @p caps. */
static void add_heap(cJSON *m, const char *name, uint32_t caps)
{
    size_t total = heap_caps_get_total_size(caps);
    size_t free_b = heap_caps_get_free_size(caps);
    cJSON *h = cJSON_AddObjectToObject(m, name);
    cJSON_AddNumberToObject(h, "total", total);
    cJSON_AddNumberToObject(h, "used", total - free_b);
    cJSON_AddNumberToObject(h, "free", free_b);
    cJSON_AddNumberToObject(h, "min_free", heap_caps_get_minimum_free_size(caps));
    cJSON_AddNumberToObject(h, "largest_block", heap_caps_get_largest_free_block(caps));
}

static esp_err_t tool_device_info(const cJSON *args, mcp_result_t *res)
{
    (void)args;
    const board_caps_t *caps = board_get_caps();
    const esp_app_desc_t *app = esp_app_get_description();
    wifi_mgr_status_t st;
    wifi_manager_get_status(&st);

    cJSON *o = cJSON_CreateObject();
    add_chip(o);
    cJSON *b = cJSON_AddObjectToObject(o, "board");
    cJSON_AddStringToObject(b, "name", caps->name);
    cJSON_AddNumberToObject(b, "width", caps->width);
    cJSON_AddNumberToObject(b, "height", caps->height);
    cJSON_AddBoolToObject(b, "touch", caps->has_touch);
    cJSON_AddBoolToObject(b, "camera", caps->has_camera);
    cJSON_AddBoolToObject(b, "backlight", caps->has_backlight);

    cJSON *f = cJSON_AddObjectToObject(o, "firmware");
    cJSON_AddStringToObject(f, "project", app->project_name);
    cJSON_AddStringToObject(f, "version", app->version);
    cJSON_AddStringToObject(f, "idf", esp_get_idf_version());
    cJSON_AddStringToObject(f, "build", app->date);
    cJSON_AddNumberToObject(f, "uptime_s", (double)(esp_timer_get_time() / 1000000));
    cJSON_AddStringToObject(f, "reset_reason", reset_reason_name(esp_reset_reason()));

    cJSON *m = cJSON_AddObjectToObject(o, "memory");
    add_heap(m, "internal", MALLOC_CAP_INTERNAL);
    add_heap(m, "psram", MALLOC_CAP_SPIRAM);
    cJSON_AddNumberToObject(m, "max_request_bytes", (double)CONFIG_MCP_MAX_BODY_KB * 1024);
    size_t lv_used, lv_max, lv_blocks, lv_fail;
    ui_engine_lv_mem_stats(&lv_used, &lv_max, &lv_blocks, &lv_fail);
    cJSON *lv = cJSON_AddObjectToObject(m, "ui_heap");
    cJSON_AddNumberToObject(lv, "used", lv_used);
    cJSON_AddNumberToObject(lv, "max_used", lv_max);
    cJSON_AddNumberToObject(lv, "blocks", lv_blocks);
    cJSON_AddNumberToObject(lv, "failed_allocs", lv_fail);

    cJSON *d = ui_engine_display_info();
    if (d) {
        cJSON_AddBoolToObject(d, "touch", caps->has_touch);
        cJSON_AddItemToObject(o, "display", d);
    }

    cJSON *w = cJSON_AddObjectToObject(o, "wifi");
    cJSON_AddStringToObject(w, "mode", wifi_manager_mode_name(st.mode));
    cJSON_AddBoolToObject(w, "connected", st.sta_connected);
    cJSON_AddStringToObject(w, "ip", st.sta_connected ? st.sta_ip : st.ap_ip);

    ESP_LOGD(TAG, "device_info");
    mcp_result_json(res, o);
    return ESP_OK;
}

static const mcp_tool_t TOOLS[] = {
    {
        .name = "device_info",
        .description = "System information. Call this first. Returns the microcontroller "
                       "(model, revision, cores, CPU MHz, flash/PSRAM size, Wi-Fi co-processor), "
                       "board (panel size, touch, camera, backlight), display (current "
                       "width/height, rotation, orientation, color depth; content = area usable "
                       "by ui_render), firmware (version, ESP-IDF, LVGL, uptime, reset reason), "
                       "memory in bytes (internal RAM and PSRAM: total, used, free, min_free, "
                       "largest_block; UI heap; max request size) and a Wi-Fi summary.",
        .input_schema = "{\"type\":\"object\",\"properties\":{}}",
        .fn = tool_device_info,
    },
};

esp_err_t tools_system_register(void)
{
    return tools_register_array(TOOLS, sizeof(TOOLS) / sizeof(TOOLS[0]));
}
