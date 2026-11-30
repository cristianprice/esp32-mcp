#include "board_api.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "lvgl.h"

static const char *TAG = "app";

void app_main(void)
{
    const board_caps_t *caps = board_get_caps();
    ESP_LOGI(TAG, "board=%s %ux%u PSRAM free=%u KB", caps->name, caps->width, caps->height,
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));

    ESP_ERROR_CHECK(board_display_start());

    if (board_display_lock(0)) {
        lv_obj_t *label = lv_label_create(lv_screen_active());
        lv_label_set_text_fmt(label, "ESP32 MCP\n%s\n%ux%u booting...", caps->name, caps->width, caps->height);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(label);
        board_display_unlock();
    }
    board_backlight_set(100);
}
