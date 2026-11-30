# board_api implementation for the Waveshare ESP32-P4-WIFI6-Touch-LCD-3.5.
# Added to the build only when MCP_BOARD=waveshare_p4_lcd35 (see top-level CMakeLists.txt).
# The vendor BSP and LVGL are managed dependencies declared in idf_component.yml.
idf_component_register(SRCS "board_waveshare_p4_lcd35.c" "board_power.c"
                       REQUIRES board_api
                       PRIV_REQUIRES esp_timer log esp_driver_gpio esp_driver_i2c)
