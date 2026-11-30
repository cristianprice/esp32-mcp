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
 *
 * Wi-Fi management and the MCP HTTP server are later phases; their UI hooks
 * are already in place (see on_action()).
 */
#include "board_api.h"
#include "cmd_queue.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "ui.h"

static const char *TAG = "app";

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
        ESP_LOGI(TAG, "Wi-Fi config pressed (Wi-Fi manager not implemented yet)");
        break;
    case UI_ACTION_MCP_TOGGLE:
        ESP_LOGI(TAG, "MCP toggle pressed (MCP server not implemented yet)");
        break;
    }
}

void app_main(void)
{
    const board_caps_t *caps = board_get_caps();
    ESP_LOGI(TAG, "board=%s %ux%u PSRAM free=%u KB", caps->name, caps->width, caps->height,
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));

    /* Serializes HTTP/MCP commands so they execute one at a time, in arrival order. */
    ESP_ERROR_CHECK(cmd_queue_start(NULL));
    ESP_ERROR_CHECK(board_display_start());
    ESP_ERROR_CHECK(ui_init(on_action, NULL));
    board_backlight_set(100);
}
