#include "board_api.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"

static const board_caps_t s_caps = {
    .name = "waveshare_p4_lcd35",
    .width = BSP_LCD_H_RES,
    .height = BSP_LCD_V_RES,
    .has_touch = true,
    .has_camera = false, /* set once the camera port lands */
    .has_backlight = true,
};

const board_caps_t *board_get_caps(void)
{
    return &s_caps;
}

esp_err_t board_display_start(void)
{
    bsp_display_cfg_t cfg = {
        .lv_adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG(),
        .rotation = ESP_LV_ADAPTER_ROTATE_0,
        .tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_NONE,
    };
    return bsp_display_start_with_config(&cfg) ? ESP_OK : ESP_FAIL;
}

bool board_display_lock(uint32_t timeout_ms)
{
    return bsp_display_lock(timeout_ms);
}

void board_display_unlock(void)
{
    bsp_display_unlock();
}

esp_err_t board_backlight_set(int percent)
{
    return bsp_display_brightness_set(percent);
}
