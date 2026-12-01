/**
 * @file main.c
 * @brief Application entry point: brings the subsystems up in order and wires them together.
 *
 * Boot sequence:
 *   1. Report the board and free PSRAM (sanity check that PSRAM is enabled).
 *   2. Start the command queue that serializes HTTP/MCP requests.
 *   3. Start the display/touch/LVGL stack through the board HAL.
 *   4. Build the UI (toolbar + home screen).
 *   5. Turn the backlight on only after the first screen exists, so the user
 *      never sees uninitialized panel memory.
 *   6. Start the Wi-Fi manager (saved STA/AP config, or a generated hotspot on
 *      first boot). Its status updates are mirrored on the toolbar.
 *   7. Register the MCP tools and start the MCP control task. The server is
 *      started/stopped from the home screen button (or at boot with
 *      CONFIG_MCP_AUTOSTART); its URL follows the current Wi-Fi address.
 *
 * Diagnostics: the boot banner logs the reset reason (to spot crash loops and
 * brownouts), firmware/IDF versions, and free memory after every stage; a
 * periodic health line logs heap levels and their low-water marks.
 */
#include <stdio.h>
#include "board_api.h"
#include "cmd_queue.h"
#include "esp_heap_caps.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mcp_server.h"
#include "mcp_tools.h"
#include "ui.h"
#include "wifi_manager.h"

static const char *TAG = "app";

#define HEALTH_PERIOD_S 60  /**< Interval of the periodic memory/health log line. */
#define CMD_QUEUE_STACK 16384  /**< Worker runs JSON-RPC dispatch + tools (cJSON recursion). */

/* Notification bits for the MCP control task. */
#define MCP_CTL_TOGGLE BIT0   /**< Start the server if stopped, stop it if running. */
#define MCP_CTL_REFRESH BIT1  /**< Wi-Fi address changed: update the URL shown. */
#define MCP_CTL_POWER_OFF BIT2 /**< PWR button: stop requests, then shut down the PMIC. */

static TaskHandle_t s_mcp_ctl;

/** Readable reset reason, so crash loops and brownouts stand out in the log. */
static const char *reset_reason_name(esp_reset_reason_t r)
{
    switch (r) {
    case ESP_RST_POWERON:   return "power-on";
    case ESP_RST_EXT:       return "external pin";
    case ESP_RST_SW:        return "software (esp_restart)";
    case ESP_RST_PANIC:     return "PANIC (crash)";
    case ESP_RST_INT_WDT:   return "interrupt watchdog";
    case ESP_RST_TASK_WDT:  return "task watchdog";
    case ESP_RST_WDT:       return "other watchdog";
    case ESP_RST_DEEPSLEEP: return "deep sleep wake";
    case ESP_RST_BROWNOUT:  return "BROWNOUT (power supply)";
    case ESP_RST_USB:       return "USB";
    case ESP_RST_JTAG:      return "JTAG";
    default:                return "unknown";
    }
}

/** Logs free internal RAM and PSRAM, tagged with the boot stage just completed. */
static void log_mem(const char *stage)
{
    ESP_LOGI(TAG, "[%s] free internal %u KB, PSRAM %u KB (t=%lld ms)", stage,
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
             (long long)(esp_timer_get_time() / 1000));
}

/** Periodic health line: current free heap and the minimum ever seen (leak/fragmentation hint). */
static void health_cb(void *arg)
{
    ESP_LOGI(TAG, "health: internal %u KB (min %u, largest %u), PSRAM %u KB (min %u), uptime %lld s",
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
             (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM) / 1024),
             (long long)(esp_timer_get_time() / 1000000));
}

/** Shows the server state and its URL (STA address if connected, else the hotspot's). */
static void mcp_publish_state(void)
{
    bool running = mcp_server_is_running();
    char url[48] = "";
    if (running) {
        wifi_mgr_status_t st;
        wifi_manager_get_status(&st);
        const char *ip = st.sta_connected ? st.sta_ip : (st.ap_active ? st.ap_ip : "");
        if (ip[0]) {
            if (CONFIG_MCP_HTTP_PORT == 80) {
                snprintf(url, sizeof(url), "http://%s/mcp", ip);
            } else {
                snprintf(url, sizeof(url), "http://%s:%d/mcp", ip, CONFIG_MCP_HTTP_PORT);
            }
        }
    }
    ui_set_mcp_running(running, url);
}

/**
 * Starts/stops the MCP server outside the LVGL task: httpd_stop() waits for
 * an in-flight request, which may itself need the display lock.
 */
static void mcp_ctl_task(void *arg)
{
#ifdef CONFIG_MCP_AUTOSTART
    xTaskNotify(xTaskGetCurrentTaskHandle(), MCP_CTL_TOGGLE, eSetBits);
#endif
    for (;;) {
        uint32_t bits = 0;
        xTaskNotifyWait(0, UINT32_MAX, &bits, portMAX_DELAY);
        if (bits & MCP_CTL_POWER_OFF) {
            bool was_running = mcp_server_is_running();
            esp_err_t err = mcp_server_stop();
            if (err == ESP_OK) {
                err = board_power_off();
            }
            ESP_LOGE(TAG, "power-off failed: %s", esp_err_to_name(err));
            if (was_running) {
                esp_err_t restart_err = mcp_server_start();
                if (restart_err != ESP_OK) {
                    ESP_LOGE(TAG, "MCP restore failed: %s", esp_err_to_name(restart_err));
                }
            }
            mcp_publish_state();
            continue;
        }
        if (bits & MCP_CTL_TOGGLE) {
            esp_err_t err = mcp_server_is_running() ? mcp_server_stop() : mcp_server_start();
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "MCP toggle failed: %s", esp_err_to_name(err));
            }
            log_mem("mcp");
        }
        mcp_publish_state();
    }
}

static void on_power_button(void *user_ctx)
{
    xTaskNotify(s_mcp_ctl, MCP_CTL_POWER_OFF, eSetBits);
}

/**
 * Handles taps on the home screen buttons.
 *
 * Runs in the LVGL task with the display lock held: only kick off work here
 * (post to a task/queue) and report progress back via ui_set_*().
 */
static void on_action(ui_action_t action, void *user_ctx)
{
    switch (action) {
    case UI_ACTION_WIFI_CONFIG:
        /* The UI opens its Wi-Fi screen itself; nothing else to do here. */
        break;
    case UI_ACTION_MCP_TOGGLE:
        ESP_LOGI(TAG, "MCP toggle pressed");
        if (s_mcp_ctl) {
            xTaskNotify(s_mcp_ctl, MCP_CTL_TOGGLE, eSetBits);
        }
        break;
    }
}

/**
 * Mirrors Wi-Fi status changes on the toolbar.
 *
 * Runs in the Wi-Fi manager task; ui_set_*() take the display lock themselves.
 */
static void on_wifi_status(const wifi_mgr_status_t *st, void *user_ctx)
{
    ESP_LOGI(TAG, "wifi: mode=%s sta=%s '%s' %s | ap=%s '%s' %s clients=%u%s",
             wifi_manager_mode_name(st->mode), st->sta_connected ? "up" : "down", st->sta_ssid,
             st->sta_ip, st->ap_active ? "on" : "off", st->ap_ssid, st->ap_ip,
             (unsigned)st->ap_clients, st->sta_fallback ? " (fallback)" : "");
    ui_set_sta(st->sta_connected, st->sta_ssid, st->sta_ip, st->sta_mac);
    ui_set_ap(st->ap_active, st->ap_ssid, st->ap_ip, st->ap_mac);
    if (s_mcp_ctl) {
        xTaskNotify(s_mcp_ctl, MCP_CTL_REFRESH, eSetBits);
    }
}

void app_main(void)
{
    const esp_app_desc_t *app = esp_app_get_description();
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    const esp_reset_reason_t rr = esp_reset_reason();
    ESP_LOGI(TAG, "==== %s %s (IDF %s, built %s %s) ====", app->project_name, app->version,
             app->idf_ver, app->date, app->time);
    ESP_LOGI(TAG, "chip model %d rev v%d.%d, %d cores; reset reason: %s", (int)chip.model,
             chip.revision / 100, chip.revision % 100, chip.cores, reset_reason_name(rr));
    if (rr == ESP_RST_PANIC || rr == ESP_RST_BROWNOUT || rr == ESP_RST_INT_WDT ||
        rr == ESP_RST_TASK_WDT || rr == ESP_RST_WDT) {
        ESP_LOGW(TAG, "previous run ended abnormally (%s)", reset_reason_name(rr));
    }

    const board_caps_t *caps = board_get_caps();
    ESP_LOGI(TAG, "board=%s %ux%u touch=%d camera=%d backlight=%d", caps->name, caps->width,
             caps->height, caps->has_touch, caps->has_camera, caps->has_backlight);
    log_mem("boot");

    /* Serializes HTTP/MCP commands so they execute one at a time, in arrival order. */
    cmd_queue_config_t qcfg = CMD_QUEUE_DEFAULT_CONFIG();
    qcfg.stack_size = CMD_QUEUE_STACK;
    ESP_ERROR_CHECK(cmd_queue_start(&qcfg));
    ESP_ERROR_CHECK(board_display_start());
    log_mem("display");
    ESP_ERROR_CHECK(ui_init(on_action, NULL));
    log_mem("ui");

    /* Not fatal: without Wi-Fi the device still runs its local UI. */
    esp_err_t err = wifi_manager_start(on_wifi_status, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi manager failed to start: %s", esp_err_to_name(err));
    }
    log_mem("wifi");

    if (mcp_tools_register_all() != ESP_OK) {
        ESP_LOGE(TAG, "some MCP tools failed to register (see above)");
    }
    if (xTaskCreate(mcp_ctl_task, "mcp_ctl", 4096, NULL, 4, &s_mcp_ctl) != pdPASS) {
        ESP_LOGE(TAG, "MCP control task not created");
    } else {
        err = board_power_start(on_power_button, NULL);
        if (err != ESP_OK && err != ESP_ERR_NOT_SUPPORTED) {
            ESP_LOGE(TAG, "power button unavailable: %s", esp_err_to_name(err));
        }
    }

    const esp_timer_create_args_t health_args = {.callback = health_cb, .name = "health"};
    esp_timer_handle_t health_timer;
    if (esp_timer_create(&health_args, &health_timer) == ESP_OK) {
        esp_timer_start_periodic(health_timer, (uint64_t)HEALTH_PERIOD_S * 1000000);
    }
    ESP_LOGI(TAG, "boot complete");
}
