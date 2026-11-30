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
    char instr[512];
    snprintf(instr, sizeof(instr),
             "You control an ESP32 device (board '%s') with a %ux%u touch display%s. "
             "Call device_info first to learn its capabilities and state. "
             "Tool calls run one at a time in order. Changing Wi-Fi settings drops the "
             "current connection; the device must then be reached at its new address.",
             caps->name, caps->width, caps->height, caps->has_camera ? " and a camera" : "");
    mcp_server_set_instructions(instr);

    esp_err_t err = tools_system_register();
    esp_err_t e2 = tools_wifi_register();
    if (err == ESP_OK) {
        err = e2;
    }
    ESP_LOGI(TAG, "tools registered (%s)", esp_err_to_name(err));
    return err;
}
