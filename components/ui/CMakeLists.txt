# On-device UI. One compilation unit per feature/screen:
#   ui.c                         public API (ui.h): init, locking, action dispatch
#   ui_theme.c                   colors, fonts, resolution-based metrics
#   widgets/ui_toolbar.c         persistent Wi-Fi status bar (STA + AP)
#   widgets/ui_action_button.c   square symbol + caption button
#   screens/screen_home.c        home screen (Wi-Fi config, MCP start/stop)
#   screens/screen_wifi.c        Wi-Fi config: join (scan/password) and hotspot tabs
#   ui_lv_mem.c                  LVGL heap in PSRAM (LV_USE_CUSTOM_MALLOC)
#   engine/ue_core.c             JSON UI engine (ui_engine.h): render/update/delete/tree
#   engine/ue_props.c            common node props: geometry, flags, flex/grid layout
#   engine/ue_style.c            style props, colors, fonts, {symbol} text
#   engine/ue_w_basic.c          containers, text, buttons, checkbox, switch
#   engine/ue_w_value.c          bar, slider, arc, spinbox, scale, led, spinner
#   engine/ue_w_select.c         dropdown, roller, list, menu, calendar
#   engine/ue_w_data.c           chart, table
#   engine/ue_w_cont.c           tabview, tileview, win, msgbox
#   engine/ue_w_misc.c           line, keyboard, qrcode, barcode
#   engine/ue_call.c             widget methods (ui_widget_call), animations (ui_animate)
#   engine/ue_gfx.c              graphics buffers, image codecs/assets, JPEG snapshots
#   engine/ue_w_gfx.c            canvas and image widgets
#   engine/ue_canvas.c           drawing primitives and bulk pixel operations
# Only include/ is public; priv_include/ is shared between the units above.
# LVGL comes from idf_component.yml (managed dependency).
idf_component_register(SRCS "ui.c"
                            "ui_theme.c"
                            "widgets/ui_toolbar.c"
                            "widgets/ui_action_button.c"
                            "screens/screen_home.c"
                            "screens/screen_wifi.c"
                            "ui_lv_mem.c"
                            "engine/ue_core.c"
                            "engine/ue_props.c"
                            "engine/ue_style.c"
                            "engine/ue_w_basic.c"
                            "engine/ue_w_value.c"
                            "engine/ue_w_select.c"
                            "engine/ue_w_data.c"
                            "engine/ue_w_cont.c"
                            "engine/ue_w_misc.c"
                            "engine/ue_call.c"
                            "engine/ue_gfx.c"
                            "engine/ue_w_gfx.c"
                            "engine/ue_canvas.c"
                            "engine/ue_camera.c"
                            "engine/ue_display.c"
                            "engine/ue_responsive.c"
                            "engine/ue_events.c"
                            "engine/ue_event_ring.c"
                       INCLUDE_DIRS "include"
                       PRIV_INCLUDE_DIRS "priv_include" "engine"
                       REQUIRES board_api json
                       PRIV_REQUIRES log wifi_manager heap esp_timer mbedtls nvs_flash)
