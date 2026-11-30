/**
 * @file board_waveshare_p4_lcd35.c
 * @brief board_api implementation for the Waveshare ESP32-P4-WIFI6-Touch-LCD-3.5.
 *
 * Hardware: ESP32-P4 (silicon v3.x), ST7796 320x480 panel on SPI, FT6336 touch
 * on I2C (0x38), 32 MB PSRAM, ESP32-C6 Wi-Fi co-processor over SDIO.
 *
 * This port is a thin wrapper around the vendor BSP
 * (waveshare/esp32_p4_wifi6_touch_lcd_3_5, pinned in idf_component.yml). The
 * BSP in turn uses espressif/esp_lvgl_adapter, which owns the LVGL task, the
 * draw buffers, and the recursive LVGL mutex exposed here as the display lock.
 */
#include "board_api.h"
#include "bsp/esp-bsp.h"
#include "bsp/display.h"

/* Capabilities reported to the rest of the firmware. Resolution comes from the
 * BSP so it always matches the panel driver configuration. */
static const board_caps_t s_caps = {
    .name = "waveshare_p4_lcd35",
    .width = BSP_LCD_H_RES,
    .height = BSP_LCD_V_RES,
    .has_touch = true,
    .has_camera = false, /* OV5647 MIPI-CSI capture is not wired up yet */
    .has_backlight = true,
};

const board_caps_t *board_get_caps(void)
{
    return &s_caps;
}

esp_err_t board_display_start(void)
{
    /*
     * Same settings as bsp_display_start(), spelled out so they are easy to
     * change: default adapter config (task, buffers), portrait orientation,
     * and no tear avoidance (the SPI ST7796 has no TE line wired). Touch flags
     * are left zero because the FT6336 axes already match the panel.
     */
    bsp_display_cfg_t cfg = {
        .lv_adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG(),
        .rotation = ESP_LV_ADAPTER_ROTATE_0,
        .tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_NONE,
    };
    /* Initializes SPI, the panel, touch, the LEDC backlight, and starts the LVGL task. */
    return bsp_display_start_with_config(&cfg) ? ESP_OK : ESP_FAIL;
}

bool board_display_lock(uint32_t timeout_ms)
{
    /* The BSP forwards to esp_lv_adapter_lock(int32_t), where -1 means "wait
     * forever"; BOARD_LOCK_FOREVER (UINT32_MAX) converts to exactly -1. */
    return bsp_display_lock(timeout_ms);
}

void board_display_unlock(void)
{
    bsp_display_unlock();
}

esp_err_t board_backlight_set(int percent)
{
    /* LEDC PWM duty, 0..100 %. */
    return bsp_display_brightness_set(percent);
}
