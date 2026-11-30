# On-device UI. One compilation unit per feature/screen:
#   ui.c                         public API (ui.h): init, locking, action dispatch
#   ui_theme.c                   colors, fonts, resolution-based metrics
#   widgets/ui_toolbar.c         persistent Wi-Fi status bar (STA + AP)
#   widgets/ui_action_button.c   square symbol + caption button
#   screens/screen_home.c        home screen (Wi-Fi config, MCP start/stop)
#   screens/screen_wifi.c        Wi-Fi config: join (scan/password) and hotspot tabs
# Only include/ is public; priv_include/ is shared between the units above.
# LVGL comes from idf_component.yml (managed dependency).
idf_component_register(SRCS "ui.c"
                            "ui_theme.c"
                            "widgets/ui_toolbar.c"
                            "widgets/ui_action_button.c"
                            "screens/screen_home.c"
                            "screens/screen_wifi.c"
                       INCLUDE_DIRS "include"
                       PRIV_INCLUDE_DIRS "priv_include"
                       REQUIRES board_api
                       PRIV_REQUIRES log wifi_manager)
