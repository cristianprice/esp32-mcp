idf_component_register(SRCS "board_waveshare_s3_lcd7.c" "board_display.c"
                       INCLUDE_DIRS "."
                       REQUIRES board_api lvgl
                       PRIV_REQUIRES esp_lcd esp_lcd_touch_gt911 esp_driver_i2c
                                     esp_driver_gpio esp_timer freertos heap log)
