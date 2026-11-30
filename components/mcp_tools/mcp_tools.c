/**
 * @file mcp_tools.c
 * @brief Tool registration entry point and server instructions.
 */
#include "mcp_tools.h"

#include <stdio.h>
#include "board_api.h"
#include "esp_log.h"
#include "tools_internal.h"

static const char *TAG = "mcp_tools";

esp_err_t tools_register_array(const mcp_tool_t *tools, size_t count)
{
    esp_err_t first = ESP_OK;
    for (size_t i = 0; i < count; i++) {
        esp_err_t err = mcp_server_register_tool(&tools[i]);
        if (err != ESP_OK && first == ESP_OK) {
            first = err;
        }
    }
    return first;
}

esp_err_t mcp_tools_register_all(void)
{
    const board_caps_t *caps = board_get_caps();
    char instr[1536];
    snprintf(instr, sizeof(instr),
             "You control an ESP32 device (board '%s') with a %ux%u touch display%s. "
             "Call device_info first to learn its capabilities and state. "
             "Tool calls run one at a time in order. Changing Wi-Fi settings drops the "
             "current connection; the device must then be reached at its new address. "
             "To show something on screen use ui_render (see ui_list_widgets for widgets "
             "and styles), change it with ui_update and check placement with ui_get_tree. "
             "ui_widget_call runs widget methods (chart points, tabs, scrolling) and "
             "ui_animate moves, fades, rotates or fills widgets. "
             "For free-form graphics use canvas_draw / canvas_set_pixels. "
             "canvas_load_image loads reusable PNG/JPEG/BMP refs. "
             "ui_screenshot and canvas_get_image return JPEG image content. "
             "Read display_get before drawing; display_set rotates the display. "
             "ui_get_events polls widget/canvas touch events; ui_layout_report checks layouts.%s",
             caps->name, caps->width, caps->height, caps->has_camera ? " and a camera" : "",
             caps->has_camera ? " camera_capture takes a JPEG photo (camera_status reports the sensor)." : "");
    mcp_server_set_instructions(instr);

    esp_err_t err = tools_system_register();
    esp_err_t e2 = tools_wifi_register();
    esp_err_t e3 = tools_ui_register();
    esp_err_t e4 = tools_gfx_register();
    esp_err_t e5 = tools_events_register();
    esp_err_t e6 = tools_display_register();
    esp_err_t e7 = tools_camera_register();
    if (err == ESP_OK) {
        err = e2 != ESP_OK ? e2 : e3 != ESP_OK ? e3 : e4 != ESP_OK ? e4 :
              e5 != ESP_OK ? e5 : e6 != ESP_OK ? e6 : e7;
    }
    ESP_LOGI(TAG, "tools registered (%s)", esp_err_to_name(err));
    return err;
}
