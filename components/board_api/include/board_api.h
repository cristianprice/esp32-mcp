#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *name;
    uint16_t width;
    uint16_t height;
    bool has_touch;
    bool has_camera;
    bool has_backlight;
} board_caps_t;

const board_caps_t *board_get_caps(void);

/* Starts the display, touch, and LVGL task. LVGL is ready on return. */
esp_err_t board_display_start(void);

/* All LVGL calls from non-LVGL tasks must be wrapped in lock/unlock. */
bool board_display_lock(uint32_t timeout_ms);
void board_display_unlock(void);

esp_err_t board_backlight_set(int percent);

#ifdef __cplusplus
}
#endif
