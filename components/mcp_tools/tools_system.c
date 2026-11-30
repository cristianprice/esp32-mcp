/**
 * @file tools_system.c
 * @brief device_info: board capabilities, firmware, memory and network state.
 */
#include <string.h>
#include "board_api.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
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

static esp_err_t tool_device_info(const cJSON *args, mcp_result_t *res)
{
    (void)args;
    const board_caps_t *caps = board_get_caps();
    const esp_app_desc_t *app = esp_app_get_description();
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    wifi_mgr_status_t st;
    wifi_manager_get_status(&st);

    cJSON *o = cJSON_CreateObject();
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
    cJSON_AddStringToObject(f, "chip", CONFIG_IDF_TARGET);
    cJSON_AddNumberToObject(f, "chip_revision", chip.revision);
    cJSON_AddNumberToObject(f, "cores", chip.cores);
    cJSON_AddNumberToObject(f, "uptime_s", (double)(esp_timer_get_time() / 1000000));
    cJSON_AddStringToObject(f, "reset_reason", reset_reason_name(esp_reset_reason()));

    cJSON *m = cJSON_AddObjectToObject(o, "memory");
    cJSON_AddNumberToObject(m, "internal_free", heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    cJSON_AddNumberToObject(m, "internal_min_free",
                            heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    cJSON_AddNumberToObject(m, "psram_free", heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    cJSON_AddNumberToObject(m, "psram_largest_block",
                            heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    cJSON_AddNumberToObject(m, "max_request_bytes", (double)CONFIG_MCP_MAX_BODY_KB * 1024);
    size_t lv_used, lv_max, lv_blocks, lv_fail;
    ui_engine_lv_mem_stats(&lv_used, &lv_max, &lv_blocks, &lv_fail);
    cJSON *lv = cJSON_AddObjectToObject(m, "ui_heap");
    cJSON_AddNumberToObject(lv, "used", lv_used);
    cJSON_AddNumberToObject(lv, "max_used", lv_max);
    cJSON_AddNumberToObject(lv, "blocks", lv_blocks);
    cJSON_AddNumberToObject(lv, "failed_allocs", lv_fail);

    cJSON_AddItemToObject(o, "display", ui_engine_display_info());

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
        .description = "Returns the board (display size, touch, camera), firmware version, "
                       "uptime, free memory (incl. UI heap), the maximum request size, display "
                       "geometry (content = area usable by ui_render) and a Wi-Fi summary.",
        .input_schema = "{\"type\":\"object\",\"properties\":{}}",
        .fn = tool_device_info,
    },
};

esp_err_t tools_system_register(void)
{
    return tools_register_array(TOOLS, sizeof(TOOLS) / sizeof(TOOLS[0]));
}
