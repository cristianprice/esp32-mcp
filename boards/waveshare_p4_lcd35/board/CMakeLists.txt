# board_api implementation for the Waveshare ESP32-P4-WIFI6-Touch-LCD-3.5.
# Added to the build only when MCP_BOARD=waveshare_p4_lcd35 (see top-level CMakeLists.txt).
# The vendor BSP and LVGL are managed dependencies declared in idf_component.yml.

# esp_ipa 2.5.0's prebuilt libesp_ipa.a accidentally ships a test-app
# esp_video_ipa_config object (dummy sensors only) defining the same
# esp_ipa_pipeline_get_config() as esp_ipa's generated config, and the linker
# picks the prebuilt one, so esp_video_init() never finds the OV5647 tuning and
# the ISP pipeline (AE/AWB) does not start. Compile the generated config here
# under board-private names (board_ipa_config.c) and start the pipeline from
# board_camera.c instead.
idf_build_get_property(build_dir BUILD_DIR)
set(ipa_config_src "${build_dir}/esp-idf/espressif__esp_ipa/esp_video_ipa_config.c")
idf_component_register(SRCS "board_waveshare_p4_lcd35.c" "board_power.c" "board_camera.c"
                            "board_ipa_config.c"
                       REQUIRES board_api
                       PRIV_REQUIRES esp_timer log esp_driver_gpio esp_driver_i2c esp_video espressif__esp_ipa)

target_compile_definitions(${COMPONENT_LIB} PRIVATE BOARD_IPA_CONFIG_SRC="${ipa_config_src}")
