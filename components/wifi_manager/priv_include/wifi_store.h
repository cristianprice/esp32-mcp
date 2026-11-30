/**
 * @file wifi_store.h
 * @brief NVS persistence of the Wi-Fi manager configuration (private to the component).
 */
#pragma once

#include "esp_err.h"
#include "wifi_manager.h"

/**
 * @brief Initializes the default NVS partition.
 * If the partition is full or was written by a newer NVS format, it is erased
 * and re-initialized (all saved settings are lost, which is preferable to not
 * booting).
 */
esp_err_t wifi_store_init(void);

/**
 * @brief Loads the saved configuration.
 * @return ESP_OK; ESP_ERR_NVS_NOT_FOUND if nothing (or an incompatible layout)
 *         was saved; other NVS errors.
 */
esp_err_t wifi_store_load(wifi_mgr_config_t *out);

/** @brief Saves (and commits) the configuration. */
esp_err_t wifi_store_save(const wifi_mgr_config_t *cfg);
