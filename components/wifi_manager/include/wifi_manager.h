/**
 * @file wifi_manager.h
 * @brief Portable Wi-Fi manager: station (join a hotspot) or soft-AP (own hotspot).
 *
 * Built only on the standard esp_wifi API, so the same code runs on:
 *   - ESP32-S3 and other radio-equipped chips (native Wi-Fi driver);
 *   - ESP32-P4, which has no radio: esp_wifi_remote + esp_hosted forward the
 *     same API to the ESP32-C6 co-processor over SDIO (pulled in automatically
 *     for P4 by this component's idf_component.yml).
 *
 * Boot policy (wifi_manager_start()):
 *   1. Load the saved configuration from NVS. On first boot generate one:
 *      soft-AP CONFIG_WIFI_MGR_AP_SSID with a random WPA2 password, saved so
 *      the password stays stable across reboots.
 *   2. Start the saved mode. The two modes are exclusive: either the station
 *      or the soft-AP runs, never both. If the station gets no IP within
 *      CONFIG_WIFI_MGR_STA_TIMEOUT_S, the device switches to the soft-AP
 *      instead (runtime only, not saved) so it stays reachable; the next boot
 *      tries the station again.
 *
 * Threading: every function is safe to call from any task, including the LVGL
 * task with the display lock held. Operations that touch the radio (configure,
 * forget, scan) are queued to an internal task and return immediately; results
 * arrive through callbacks. Callbacks run in that internal task (never with an
 * internal lock held), so they may call back into this API.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_wifi_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WIFI_MGR_SSID_MAX 32  /**< Max SSID length (802.11), excluding the terminator. */
#define WIFI_MGR_PASS_MAX 64  /**< Max WPA passphrase length, excluding the terminator. */
#define WIFI_MGR_PASS_MIN 8   /**< Min WPA2 passphrase length (soft-AP is never open). */

/** @brief Which interfaces are enabled. */
typedef enum {
    WIFI_MGR_MODE_STA,    /**< Station only: join an existing hotspot. */
    WIFI_MGR_MODE_AP,     /**< Soft-AP only: create a hotspot. */
    /* Station + soft-AP together is intentionally not offered (exclusive modes). */
} wifi_mgr_mode_t;

/** @brief Persistent configuration (what the user asked for). */
typedef struct {
    wifi_mgr_mode_t mode;
    char sta_ssid[WIFI_MGR_SSID_MAX + 1];  /**< Network to join; empty = none saved. */
    char sta_pass[WIFI_MGR_PASS_MAX + 1];  /**< Empty for open networks. */
    char ap_ssid[WIFI_MGR_SSID_MAX + 1];   /**< Own hotspot name. */
    char ap_pass[WIFI_MGR_PASS_MAX + 1];   /**< Own hotspot WPA2 password (>= 8 chars). */
    uint8_t ap_channel;                    /**< Soft-AP channel, 1..13. */
} wifi_mgr_config_t;

/** @brief Live state (what is actually running). */
typedef struct {
    wifi_mgr_mode_t mode;                  /**< Active mode (AP after a fallback even if STA is saved). */
    bool sta_connected;                    /**< Associated and IP obtained. */
    bool sta_fallback;                     /**< Station timed out; switched to the soft-AP for this boot. */
    char sta_ssid[WIFI_MGR_SSID_MAX + 1];  /**< Configured network ("" if none). */
    char sta_ip[16];                       /**< Dotted IPv4, "" while not connected. */
    int8_t sta_rssi;                       /**< Signal strength (dBm) when the IP was obtained. */
    char sta_mac[18];                      /**< Station interface MAC, "AA:BB:CC:DD:EE:FF" (always set). */
    bool ap_active;                        /**< Soft-AP is running. */
    char ap_ssid[WIFI_MGR_SSID_MAX + 1];
    char ap_pass[WIFI_MGR_PASS_MAX + 1];   /**< Shown on the LCD so users can join. */
    char ap_ip[16];                        /**< Gateway address, normally 192.168.4.1. */
    char ap_mac[18];                       /**< Soft-AP interface MAC (BSSID clients see; always set). */
    uint8_t ap_clients;                    /**< Stations currently associated to the soft-AP. */
} wifi_mgr_status_t;

/** @brief One scan result (deduplicated by SSID, strongest kept). */
typedef struct {
    char ssid[WIFI_MGR_SSID_MAX + 1];
    int8_t rssi;            /**< dBm. */
    uint8_t channel;
    wifi_auth_mode_t auth;  /**< WIFI_AUTH_OPEN means no password is needed. */
} wifi_mgr_ap_info_t;

/**
 * @brief Called whenever the live status changes (link up/down, IP, AP clients...).
 * @param st Snapshot; valid only for the duration of the call.
 */
typedef void (*wifi_mgr_status_cb_t)(const wifi_mgr_status_t *st, void *user_ctx);

/**
 * @brief Called once when a scan requested with wifi_manager_scan() finishes.
 * @param aps   Results sorted by descending RSSI; valid only during the call. NULL on error.
 * @param count Number of entries in @p aps.
 * @param err   ESP_OK, or the reason the scan failed.
 */
typedef void (*wifi_mgr_scan_cb_t)(const wifi_mgr_ap_info_t *aps, size_t count, esp_err_t err,
                                   void *user_ctx);

/**
 * @brief Initializes NVS, netif, the Wi-Fi driver and starts the saved mode.
 * Call once at boot. Returns after the driver is started; connection happens
 * asynchronously and is reported through @p cb.
 * @param cb       Status listener (may be NULL).
 * @param user_ctx Forwarded to @p cb.
 */
esp_err_t wifi_manager_start(wifi_mgr_status_cb_t cb, void *user_ctx);

/** @brief Copies the current live status. Never blocks on the radio. */
void wifi_manager_get_status(wifi_mgr_status_t *out);

/** @brief Copies the current configuration (including passwords). */
void wifi_manager_get_config(wifi_mgr_config_t *out);

/**
 * @brief Validates and queues a new configuration.
 *
 * Validation happens synchronously (errors are returned immediately); the
 * radio is reconfigured later by the internal task. Reconfiguring drops
 * existing connections, so a remote caller (MCP) should pass a @p delay_ms
 * large enough to deliver its HTTP response first.
 *
 * @param cfg      New configuration. STA modes need a non-empty sta_ssid;
 *                 AP modes need ap_ssid and an ap_pass of >= 8 characters.
 * @param persist  Also save to NVS so it survives reboots.
 * @param delay_ms Wait this long before applying.
 * @return ESP_OK if queued, ESP_ERR_INVALID_ARG on bad input,
 *         ESP_ERR_INVALID_STATE before start, ESP_ERR_TIMEOUT if the queue is full.
 */
esp_err_t wifi_manager_configure(const wifi_mgr_config_t *cfg, bool persist, uint32_t delay_ms);

/**
 * @brief Clears the saved station credentials and switches to soft-AP only (saved).
 * Same queuing semantics as wifi_manager_configure().
 */
esp_err_t wifi_manager_forget(uint32_t delay_ms);

/**
 * @brief Starts an asynchronous scan for nearby networks.
 * In soft-AP-only mode the station interface is enabled temporarily (the
 * hotspot stays up). Connected soft-AP clients may notice a short hiccup
 * while the radio visits other channels.
 * @return ESP_OK if started; ESP_ERR_INVALID_STATE if a scan is already running
 *         or the manager is not started.
 */
esp_err_t wifi_manager_scan(wifi_mgr_scan_cb_t cb, void *user_ctx);

/** @brief Human-readable mode name: "sta" or "ap". */
const char *wifi_manager_mode_name(wifi_mgr_mode_t mode);

#ifdef __cplusplus
}
#endif
