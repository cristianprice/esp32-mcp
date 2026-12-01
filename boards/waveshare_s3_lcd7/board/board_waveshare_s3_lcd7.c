#include <string.h>
#include "board_api.h"
#include "board_display.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_lcd_touch_gt911.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "board";
static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_outputs;
/* Keep SD deselected, USB routed to USB (not CAN), and touch out of reset. */
static uint8_t s_output_state = 0x1a;
static int s_brightness;
static bool s_started;

static const board_caps_t s_caps = {
    .name = "waveshare_s3_lcd7",
    .width = BOARD_LCD_WIDTH,
    .height = BOARD_LCD_HEIGHT,
    .has_touch = true,
    .has_camera = false,
    .has_backlight = true,
};

const board_caps_t *board_get_caps(void)
{
    return &s_caps;
}

static esp_err_t init_expander(void)
{
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = GPIO_NUM_8,
        .scl_io_num = GPIO_NUM_9,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_cfg, &s_bus), TAG, "I2C bus");
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = 0x24,
        .scl_speed_hz = 400000,
    };
    i2c_master_dev_handle_t config;
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(s_bus, &dev_cfg, &config), TAG, "CH422G config");
    uint8_t output_mode = 0x01;
    esp_err_t err = i2c_master_transmit(config, &output_mode, 1, 100);
    i2c_master_bus_rm_device(config);
    ESP_RETURN_ON_ERROR(err, TAG, "CH422G output mode");
    dev_cfg.device_address = 0x38;
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(s_bus, &dev_cfg, &s_outputs), TAG, "CH422G outputs");

    gpio_config_t irq_cfg = {
        .pin_bit_mask = 1ULL << GPIO_NUM_4,
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&irq_cfg), TAG, "touch address pin");
    ESP_RETURN_ON_ERROR(gpio_set_level(GPIO_NUM_4, 0), TAG, "touch address low");
    uint8_t reset = s_output_state & ~BIT1;
    ESP_RETURN_ON_ERROR(i2c_master_transmit(s_outputs, &reset, 1, 100), TAG, "touch reset");
    vTaskDelay(pdMS_TO_TICKS(100));
    ESP_RETURN_ON_ERROR(i2c_master_transmit(s_outputs, &s_output_state, 1, 100), TAG, "touch release");
    vTaskDelay(pdMS_TO_TICKS(200));
    return gpio_set_direction(GPIO_NUM_4, GPIO_MODE_INPUT);
}

esp_err_t board_display_start(void)
{
    if (s_started || s_bus) {
        return ESP_ERR_INVALID_STATE;
    }
    ESP_RETURN_ON_ERROR(init_expander(), TAG, "expander initialization");
    esp_lcd_rgb_panel_config_t panel_cfg = {
        .clk_src = LCD_CLK_SRC_DEFAULT,
        .timings = {
            .pclk_hz = 16000000,
            .h_res = BOARD_LCD_WIDTH,
            .v_res = BOARD_LCD_HEIGHT,
            .hsync_pulse_width = 4,
            .hsync_back_porch = 8,
            .hsync_front_porch = 8,
            .vsync_pulse_width = 4,
            .vsync_back_porch = 8,
            .vsync_front_porch = 8,
            .flags.pclk_active_neg = true,
        },
        .data_width = 16,
        .bits_per_pixel = 16,
        .num_fbs = 1,
        .bounce_buffer_size_px = BOARD_LCD_WIDTH * 10,
        .psram_trans_align = 64,
        .hsync_gpio_num = GPIO_NUM_46,
        .vsync_gpio_num = GPIO_NUM_3,
        .de_gpio_num = GPIO_NUM_5,
        .pclk_gpio_num = GPIO_NUM_7,
        .disp_gpio_num = GPIO_NUM_NC,
        .data_gpio_nums = {14, 38, 18, 17, 10, 39, 0, 45, 48, 47, 21, 1, 2, 42, 41, 40},
        .flags.fb_in_psram = true,
    };
    esp_lcd_panel_handle_t panel;
    ESP_RETURN_ON_ERROR(esp_lcd_new_rgb_panel(&panel_cfg, &panel), TAG, "RGB panel");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "RGB reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel), TAG, "RGB init");

    esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
    io_cfg.scl_speed_hz = 400000;
    esp_lcd_panel_io_handle_t touch_io;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_i2c(s_bus, &io_cfg, &touch_io), TAG, "touch IO");
    esp_lcd_touch_config_t touch_cfg = {
        .x_max = BOARD_LCD_WIDTH,
        .y_max = BOARD_LCD_HEIGHT,
        .rst_gpio_num = GPIO_NUM_NC,
        .int_gpio_num = GPIO_NUM_NC,
    };
    esp_lcd_touch_handle_t touch;
    ESP_RETURN_ON_ERROR(esp_lcd_touch_new_i2c_gt911(touch_io, &touch_cfg, &touch), TAG, "GT911");
    ESP_RETURN_ON_ERROR(board_lvgl_start(panel, touch), TAG, "LVGL");
    s_started = true;
    ESP_LOGI(TAG, "%s: RGB %ux%u, GT911, binary backlight", s_caps.name,
             s_caps.width, s_caps.height);
    return ESP_OK;
}

esp_err_t board_backlight_set(int percent)
{
    if (percent < 0 || percent > 100) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_started || !board_display_lock(BOARD_LOCK_FOREVER)) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t state = percent ? s_output_state | BIT2 : s_output_state & ~BIT2;
    esp_err_t err = i2c_master_transmit(s_outputs, &state, 1, 100);
    if (err == ESP_OK) {
        s_output_state = state;
        s_brightness = percent ? 100 : 0;
    }
    board_display_unlock();
    return err;
}

int board_backlight_get(void)
{
    return s_brightness;
}

esp_err_t board_power_start(board_power_button_cb_t cb, void *user_ctx)
{
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t board_power_off(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t board_camera_capture(board_camera_frame_t *frame, uint32_t timeout_ms)
{
    return ESP_ERR_NOT_SUPPORTED;
}

void board_camera_release(void)
{
}

esp_err_t board_camera_status(board_camera_status_t *status, bool probe)
{
    if (!status) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(status, 0, sizeof(*status));
    status->error = "This board has no camera";
    return ESP_ERR_NOT_SUPPORTED;
}
