"""Host checks for the S3 RGB flush, display lock and native touch coordinates."""

import pathlib
import subprocess
import tempfile
import unittest


SOURCE = pathlib.Path(__file__).resolve().parents[1] / "boards/waveshare_s3_lcd7/board"

STUBS = r"""
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define ESP_OK 0
#define ESP_ERR_INVALID_ARG 1
#define ESP_ERR_INVALID_STATE 2
#define ESP_ERR_NO_MEM 3
#define BOARD_LOCK_FOREVER UINT32_MAX
#define portMAX_DELAY UINT32_MAX
#define pdMS_TO_TICKS(ms) (ms)
#define pdTRUE 1
#define pdPASS 1
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
#define ESP_LOGE(...) ((void)0)
#define LV_COLOR_FORMAT_RGB565 1
#define LV_DISPLAY_RENDER_MODE_PARTIAL 1
#define LV_INDEV_TYPE_POINTER 1
#define LV_INDEV_STATE_RELEASED 0
#define LV_INDEV_STATE_PRESSED 1
typedef int esp_err_t;
typedef uint32_t TickType_t;
typedef void *SemaphoreHandle_t;
typedef void *esp_lcd_panel_handle_t;
typedef void *esp_lcd_touch_handle_t;
typedef enum {
    LV_DISPLAY_ROTATION_0, LV_DISPLAY_ROTATION_90,
    LV_DISPLAY_ROTATION_180, LV_DISPLAY_ROTATION_270,
} lv_display_rotation_t;
typedef struct { lv_display_rotation_t rotation; } lv_display_t;
typedef struct { int unused; } lv_indev_t;
typedef struct { int32_t x1, y1, x2, y2; } lv_area_t;
typedef struct { struct { int32_t x, y; } point; int state; } lv_indev_data_t;
typedef struct { uint16_t x, y; } esp_lcd_touch_point_data_t;
static inline int32_t lv_area_get_width(const lv_area_t *a) { return a->x2 - a->x1 + 1; }
static inline int32_t lv_area_get_height(const lv_area_t *a) { return a->y2 - a->y1 + 1; }
bool xSemaphoreTakeRecursive(void *, uint32_t);
void xSemaphoreGiveRecursive(void *);
void *xSemaphoreCreateRecursiveMutex(void);
void vSemaphoreDelete(void *);
void *heap_caps_malloc(size_t, int);
void heap_caps_free(void *);
void lv_init(void);
void lv_tick_set_cb(uint32_t (*)(void));
lv_display_t *lv_display_create(int, int);
void lv_display_delete(lv_display_t *);
void lv_display_set_color_format(lv_display_t *, int);
void lv_display_set_buffers(lv_display_t *, void *, void *, size_t, int);
void lv_display_set_flush_cb(lv_display_t *, void (*)(lv_display_t *, const lv_area_t *, uint8_t *));
lv_indev_t *lv_indev_create(void);
void lv_indev_delete(lv_indev_t *);
void lv_indev_set_type(lv_indev_t *, int);
void lv_indev_set_display(lv_indev_t *, lv_display_t *);
void lv_indev_set_read_cb(lv_indev_t *, void (*)(lv_indev_t *, lv_indev_data_t *));
int xTaskCreatePinnedToCore(void (*)(void *), const char *, int, void *, int, void *, int);
void vTaskDelay(uint32_t);
uint32_t lv_timer_handler(void);
int64_t esp_timer_get_time(void);
void lv_display_set_rotation(lv_display_t *, lv_display_rotation_t);
lv_display_rotation_t lv_display_get_rotation(lv_display_t *);
uint32_t lv_draw_buf_width_to_stride(int32_t, int);
void lv_draw_sw_rotate(const void *, void *, int32_t, int32_t, int32_t, int32_t,
                       lv_display_rotation_t, int);
void lv_display_rotate_area(lv_display_t *, lv_area_t *);
void lv_display_flush_ready(lv_display_t *);
int esp_lcd_panel_draw_bitmap(void *, int, int, int, int, const void *);
int esp_lcd_touch_read_data(void *);
int esp_lcd_touch_get_data(void *, esp_lcd_touch_point_data_t *, uint8_t *, uint8_t);
"""

HARNESS = r"""
#include "stubs.h"
#include <assert.h>
#include <string.h>

static uint32_t waited;
static bool lock_result = true;
static int ready, draw_error, touch_error, touch_data_error;
static uint8_t touches = 1;
static uint16_t touch_x = 799, touch_y = 479;
static lv_area_t drawn;
static const void *drawn_pixels;
static uint16_t rotated[6];
static int rotate_calls, rotated_w, rotated_h, source_stride, dest_stride;

bool xSemaphoreTakeRecursive(void *m, uint32_t ticks) { waited = ticks; return lock_result; }
void xSemaphoreGiveRecursive(void *m) {}
void lv_display_set_rotation(lv_display_t *d, lv_display_rotation_t r) { d->rotation = r; }
lv_display_rotation_t lv_display_get_rotation(lv_display_t *d) { return d->rotation; }
uint32_t lv_draw_buf_width_to_stride(int32_t w, int cf) { return w * 2; }
void lv_draw_sw_rotate(const void *src, void *dst, int32_t w, int32_t h, int32_t ss, int32_t ds,
                       lv_display_rotation_t r, int cf)
{
    ++rotate_calls;
    rotated_w = w; rotated_h = h; source_stride = ss; dest_stride = ds;
    assert(dst == rotated);
}
void lv_display_rotate_area(lv_display_t *d, lv_area_t *a)
{
    /* Stand-in for LVGL's native-panel transform, not the code under test. */
    int x1 = a->x1, y1 = a->y1, x2 = a->x2, y2 = a->y2;
    switch (d->rotation) {
    case LV_DISPLAY_ROTATION_90: *a = (lv_area_t){y1, 479-x2, y2, 479-x1}; break;
    case LV_DISPLAY_ROTATION_180: *a = (lv_area_t){799-x2, 479-y2, 799-x1, 479-y1}; break;
    case LV_DISPLAY_ROTATION_270: *a = (lv_area_t){799-y2, x1, 799-y1, x2}; break;
    default: break;
    }
}
void lv_display_flush_ready(lv_display_t *d) { ++ready; }
int esp_lcd_panel_draw_bitmap(void *panel, int x1, int y1, int x2, int y2, const void *p)
{
    assert(panel == (void *)2);
    drawn = (lv_area_t){x1,y1,x2,y2}; drawn_pixels = p;
    return draw_error;
}
int esp_lcd_touch_read_data(void *touch) { return touch_error; }
int esp_lcd_touch_get_data(void *t, esp_lcd_touch_point_data_t *point, uint8_t *n, uint8_t max)
{
    point->x = touch_x; point->y = touch_y; *n = touches;
    return touch_data_error;
}

#include "board_display.c"

int main(int argc, char **argv)
{
    assert(argc == 2);
    lv_display_t display = {0};
    s_display = &display;
    if (!strcmp(argv[1], "rotation")) {
        s_panel = (void *)2; s_rotate_buf = rotated;
        uint16_t pixels[6] = {1,2,3,4,5,6};
        const lv_area_t area = {10,20,12,21};
        const lv_area_t expected[] = {
            {10,20,13,22}, {20,467,22,470}, {787,458,790,460}, {778,10,780,13},
        };
        for (int r = 0; r < 4; ++r) {
            assert(board_display_set_rotation(r * 90) == ESP_OK);
            flush(&display, &area, (uint8_t *)pixels);
            assert(!memcmp(&drawn, &expected[r], sizeof(drawn)));
            assert(drawn_pixels == (r ? (void *)rotated : (void *)pixels));
            if (r) {
                assert(rotated_w == 3 && rotated_h == 2);
                assert(source_stride == 6);
                assert(dest_stride == (r == 2 ? 6 : 4));
            }
        }
        assert(rotate_calls == 3 && ready == 4);
        draw_error = 1;
        flush(&display, &area, (uint8_t *)pixels);
        assert(ready == 5); /* A failed transfer must not stall LVGL. */
        assert(board_display_set_rotation(45) == ESP_ERR_INVALID_ARG);
        assert(board_display_set_rotation(360) == ESP_ERR_INVALID_ARG);
        s_display = NULL;
        assert(board_display_set_rotation(0) == ESP_ERR_INVALID_STATE);
    } else if (!strcmp(argv[1], "lock")) {
        assert(!board_display_lock(0));
        s_lock = (void *)1;
        assert(board_display_lock(0) && waited == 0);
        assert(board_display_lock(25) && waited == 25);
        assert(board_display_lock(BOARD_LOCK_FOREVER) && waited == portMAX_DELAY);
        lock_result = false;
        assert(!board_display_lock(1));
    } else if (!strcmp(argv[1], "touch")) {
        lv_indev_data_t data = {0};
        for (int r = 0; r < 4; ++r) {
            display.rotation = r;
            read_touch(NULL, &data);
            assert(data.state == LV_INDEV_STATE_PRESSED);
            assert(data.point.x == 799 && data.point.y == 479);
        }
        touches = 0; read_touch(NULL, &data);
        assert(data.state == LV_INDEV_STATE_RELEASED);
        touches = 1; touch_error = 1; read_touch(NULL, &data);
        assert(data.state == LV_INDEV_STATE_RELEASED);
        touch_error = 0; touch_x = 800; read_touch(NULL, &data);
        assert(data.state == LV_INDEV_STATE_RELEASED);
        touch_x = 0; touch_y = 480; read_touch(NULL, &data);
        assert(data.state == LV_INDEV_STATE_RELEASED);
        touch_y = 0; touch_data_error = 1; read_touch(NULL, &data);
        assert(data.state == LV_INDEV_STATE_RELEASED);
    } else {
        assert(0);
    }
    return 0;
}
"""


class S3DisplayTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temp.cleanup)
        directory = pathlib.Path(cls.temp.name)
        (directory / "stubs.h").write_text(STUBS)
        for header in (
            "board_api.h", "esp_lcd_panel_ops.h", "esp_lcd_touch.h",
            "esp_heap_caps.h", "esp_log.h", "esp_timer.h", "lvgl.h",
            "freertos/FreeRTOS.h", "freertos/semphr.h", "freertos/task.h",
        ):
            path = directory / header
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text('#include "stubs.h"\n')
        (directory / "harness.c").write_text(HARNESS)
        cls.binary = directory / "s3_display_test"
        result = subprocess.run(
            ["cc", "-std=c11", "-ffunction-sections", "-fdata-sections",
             "-I", str(directory), "-I", str(SOURCE), str(directory / "harness.c"),
             "-Wl,--gc-sections", "-o", str(cls.binary)],
            capture_output=True, text=True,
        )
        if result.returncode:
            raise RuntimeError(result.stderr)

    def test_rectangular_flush_rotation_strides_and_completion(self):
        subprocess.run([self.binary, "rotation"], check=True)

    def test_nonblocking_finite_and_infinite_lock_timeouts(self):
        subprocess.run([self.binary, "lock"], check=True)

    def test_touch_stays_native_and_releases_on_error(self):
        subprocess.run([self.binary, "touch"], check=True)
