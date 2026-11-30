# Portable Wi-Fi manager (STA / soft-AP / both) on top of the standard esp_wifi API.
# On radio-less targets (ESP32-P4) idf_component.yml adds esp_wifi_remote + esp_hosted,
# which implement the same API through the on-board ESP32-C6 co-processor.
idf_component_register(SRCS "wifi_manager.c"
                            "wifi_store.c"
                       INCLUDE_DIRS "include"
                       PRIV_INCLUDE_DIRS "priv_include"
                       REQUIRES esp_wifi
                       PRIV_REQUIRES esp_event esp_netif esp_timer esp_hw_support nvs_flash freertos log)
