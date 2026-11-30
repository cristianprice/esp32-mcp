# MCP tool implementations, one unit per feature area. Tools run on the
# cmd_queue worker task (serialized), so they may block for bounded periods.
#   mcp_tools.c     registration entry point + server instructions text
#   tools_system.c  device_info
#   tools_wifi.c    wifi_status, wifi_scan, wifi_configure, wifi_forget
idf_component_register(SRCS "mcp_tools.c" "tools_system.c" "tools_wifi.c"
                       INCLUDE_DIRS "include"
                       PRIV_INCLUDE_DIRS "."
                       PRIV_REQUIRES mcp_server wifi_manager board_api json esp_app_format
                                     esp_hw_support esp_system heap esp_timer log freertos)
