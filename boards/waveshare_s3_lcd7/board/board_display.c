#include "board_api.h"
#include "board_display.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lvgl.h"

#define DRAW_BYTES (BOARD_LCD_WIDTH * 40 * sizeof(uint16_t))

static const char *TAG = "board_display";
static SemaphoreHandle_t s_lock;
static lv_display_t *s_display;
static esp_lcd_panel_handle_t s_panel;
static esp_lcd_touch_handle_t s_touch;
static void *s_draw_buf;
static void *s_rotate_buf;

bool board_display_lock(uint32_t timeout_ms)
{
    TickType_t ticks = timeout_ms == BOARD_LOCK_FOREVER ? portMAX_DELAY :
                       pdMS_TO_TICKS(timeout_ms);
    if (timeout_ms && !ticks) {
        ticks = 1;
    }
    return s_lock && xSemaphoreTakeRecursive(s_lock, ticks) == pdTRUE;
}

void board_display_unlock(void)
{
    xSemaphoreGiveRecursive(s_lock);
}

esp_err_t board_display_set_rotation(unsigned degrees)
{
    if (degrees > 270 || degrees % 90) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_display) {
        return ESP_ERR_INVALID_STATE;
    }
    lv_display_set_rotation(s_display, degrees / 90);
    return ESP_OK;
}

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    lv_area_t native = *area;
    lv_display_rotation_t rotation = lv_display_get_rotation(display);
    if (rotation != LV_DISPLAY_ROTATION_0) {
        int32_t w = lv_area_get_width(area);
        int32_t h = lv_area_get_height(area);
        uint32_t src_stride = lv_draw_buf_width_to_stride(w, LV_COLOR_FORMAT_RGB565);
        uint32_t dst_stride = lv_draw_buf_width_to_stride(
            rotation == LV_DISPLAY_ROTATION_180 ? w : h, LV_COLOR_FORMAT_RGB565);
        lv_draw_sw_rotate(pixels, s_rotate_buf, w, h, src_stride, dst_stride,
                          rotation, LV_COLOR_FORMAT_RGB565);
        pixels = s_rotate_buf;
        lv_display_rotate_area(display, &native);
    }
    /* RGB draw_bitmap copies into the continuously scanned framebuffer synchronously. */
    esp_err_t err = esp_lcd_panel_draw_bitmap(s_panel, native.x1, native.y1,
                                             native.x2 + 1, native.y2 + 1, pixels);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "RGB flush failed: %s", esp_err_to_name(err));
    }
    lv_display_flush_ready(display);
}

static void read_touch(lv_indev_t *indev, lv_indev_data_t *data)
{
    esp_lcd_touch_point_data_t point;
    uint8_t count = 0;
    data->state = LV_INDEV_STATE_RELEASED;
    if (esp_lcd_touch_read_data(s_touch) == ESP_OK &&
        esp_lcd_touch_get_data(s_touch, &point, &count, 1) == ESP_OK &&
        count && point.x < BOARD_LCD_WIDTH && point.y < BOARD_LCD_HEIGHT) {
        /* LVGL transforms native coordinates once using the display rotation. */
        data->point.x = point.x;
        data->point.y = point.y;
        data->state = LV_INDEV_STATE_PRESSED;
    }
}

static uint32_t tick_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void display_task(void *arg)
{
    for (;;) {
        board_display_lock(BOARD_LOCK_FOREVER);
        uint32_t delay = lv_timer_handler();
        board_display_unlock();
        if (delay < 2) {
            delay = 2;
        } else if (delay > 20) {
            delay = 20;
        }
        vTaskDelay(pdMS_TO_TICKS(delay));
    }
}

esp_err_t board_lvgl_start(esp_lcd_panel_handle_t panel, esp_lcd_touch_handle_t touch)
{
    if (s_lock) {
        return ESP_ERR_INVALID_STATE;
    }
    s_draw_buf = heap_caps_malloc(DRAW_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_rotate_buf = heap_caps_malloc(DRAW_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_lock = xSemaphoreCreateRecursiveMutex();
    if (!s_draw_buf || !s_rotate_buf || !s_lock) {
        goto fail;
    }
    s_panel = panel;
    s_touch = touch;
    lv_init();
    lv_tick_set_cb(tick_ms);
    s_display = lv_display_create(BOARD_LCD_WIDTH, BOARD_LCD_HEIGHT);
    if (!s_display) {
        goto fail;
    }
    lv_display_set_color_format(s_display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(s_display, s_draw_buf, NULL, DRAW_BYTES, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(s_display, flush);
    lv_indev_t *input = lv_indev_create();
    if (!input) {
        goto fail;
    }
    lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(input, s_display);
    lv_indev_set_read_cb(input, read_touch);
    if (xTaskCreatePinnedToCore(display_task, "board_lvgl", 8192, NULL, 4, NULL, 1) != pdPASS) {
        lv_indev_delete(input);
        goto fail;
    }
    return ESP_OK;

fail:
    if (s_display) {
        lv_display_delete(s_display);
        s_display = NULL;
    }
    if (s_lock) {
        vSemaphoreDelete(s_lock);
        s_lock = NULL;
    }
    heap_caps_free(s_draw_buf);
    heap_caps_free(s_rotate_buf);
    s_draw_buf = NULL;
    s_rotate_buf = NULL;
    return ESP_ERR_NO_MEM;
}
