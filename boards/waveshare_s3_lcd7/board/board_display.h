#pragma once

#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch.h"

#define BOARD_LCD_WIDTH 800
#define BOARD_LCD_HEIGHT 480

esp_err_t board_lvgl_start(esp_lcd_panel_handle_t panel, esp_lcd_touch_handle_t touch);
