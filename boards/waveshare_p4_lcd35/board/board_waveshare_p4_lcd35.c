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
#include "esp_heap_caps.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "board";
static int s_brightness = 100;

static esp_err_t panel_rotation(unsigned degrees)
{
    esp_lcd_panel_handle_t panel = bsp_display_get_panel_handle();
    esp_err_t err = esp_lcd_panel_swap_xy(panel, degrees == 90 || degrees == 270);
    if (err == ESP_OK) {
        /* Native portrait has MX set by the BSP. Keep touch in native coordinates;
         * LVGL applies the corresponding clockwise input transform exactly once. */
        err = esp_lcd_panel_mirror(panel, degrees == 0 || degrees == 90,
                                  degrees == 90 || degrees == 180);
    }
    return err;
}

esp_err_t board_display_set_rotation(unsigned degrees)
{
    if (degrees > 270 || degrees % 90) {
        return ESP_ERR_INVALID_ARG;
    }
    lv_display_t *display = lv_display_get_default();
    if (!display || !bsp_display_get_panel_handle()) {
        return ESP_ERR_INVALID_STATE;
    }
    unsigned old = (unsigned)lv_display_get_rotation(display) * 90;
    esp_err_t err = panel_rotation(degrees);
    if (err != ESP_OK) {
        panel_rotation(old);
        return err;
    }
    lv_display_set_rotation(display, degrees / 90);
    return ESP_OK;
}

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
    ESP_LOGI(TAG, "%s: starting display %ux%u (rotation 0, touch %s)", s_caps.name,
             (unsigned)s_caps.width, (unsigned)s_caps.height, s_caps.has_touch ? "on" : "off");
    const int64_t t0 = esp_timer_get_time();
    const size_t psram_before = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    /* Initializes SPI, the panel, touch, the LEDC backlight, and starts the LVGL task. */
    if (!bsp_display_start_with_config(&cfg)) {
        ESP_LOGE(TAG, "bsp_display_start_with_config failed (see BSP/adapter errors above)");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "display started in %lld ms, buffers used %u KB PSRAM",
             (long long)(esp_timer_get_time() - t0) / 1000,
             (unsigned)((psram_before - heap_caps_get_free_size(MALLOC_CAP_SPIRAM)) / 1024));
    return ESP_OK;
}

bool board_display_lock(uint32_t timeout_ms)
{
    /* The BSP forwards to esp_lv_adapter_lock(int32_t), where -1 means "wait
     * forever"; BOARD_LOCK_FOREVER (UINT32_MAX) converts to exactly -1. */
    if (bsp_display_lock(timeout_ms)) {
        return true;
    }
    /* Forever-waits cannot fail; a timeout usually means the LVGL task is stuck. */
    ESP_LOGW(TAG, "display lock timeout after %lu ms (task '%s')", (unsigned long)timeout_ms,
             pcTaskGetName(NULL));
    return false;
}

void board_display_unlock(void)
{
    bsp_display_unlock();
}

esp_err_t board_backlight_set(int percent)
{
    if (percent < 0 || percent > 100) {
        return ESP_ERR_INVALID_ARG;
    }
    /* LEDC PWM duty, 0..100 %. */
    esp_err_t err = bsp_display_brightness_set(percent);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "backlight %d%% failed: %s", percent, esp_err_to_name(err));
    } else {
        s_brightness = percent;
        ESP_LOGD(TAG, "backlight %d%%", percent);
    }
    return err;
}

int board_backlight_get(void)
{
    return s_brightness;
}
