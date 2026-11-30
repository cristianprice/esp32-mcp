# MCP tool implementations, one unit per feature area. Tools run on the
# cmd_queue worker task (serialized), so they may block for bounded periods.
#   mcp_tools.c     registration entry point + server instructions text
#   tools_system.c  device_info (system information)
#   tools_wifi.c    wifi_status, wifi_scan, wifi_configure, wifi_forget
#   tools_ui.c      ui_render, ui_update, ui_delete, ui_clear, ui_get_tree, ui_list_widgets
#   tools_gfx.c     canvas operations, image assets, and JPEG screenshots
#   tools_camera.c  camera_capture, camera_status (only on boards with a camera)
idf_component_register(SRCS "mcp_tools.c" "tools_system.c" "tools_wifi.c" "tools_ui.c" "tools_gfx.c"
                            "tools_events.c" "tools_display.c" "tools_camera.c"
                       INCLUDE_DIRS "include"
                       PRIV_INCLUDE_DIRS "."
                       PRIV_REQUIRES mcp_server wifi_manager ui board_api json esp_app_format
                                     esp_hw_support esp_system heap esp_timer log freertos
                                     spi_flash)
