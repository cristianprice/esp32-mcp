/**
 * @file ui.h
 * @brief Public API of the on-device user interface.
 *
 * The UI consists of:
 *   - a persistent status toolbar (top of every screen) showing the Wi-Fi
 *     station link (joined hotspot) and the soft-AP (own hotspot), each with
 *     its SSID and IP address;
 *   - the home screen with two large action buttons: Wi-Fi configuration and
 *     MCP server start/stop;
 *   - the Wi-Fi screen (opened by the Wi-Fi button): join a network from a
 *     scan list or run the device's own hotspot (exclusive modes).
 *
 * Internally each feature/screen is a separate compilation unit (see
 * priv_include/ and the widgets/ and screens/ folders); only this header is
 * visible to other components.
 *
 * Threading: all functions in this header are safe to call from any task.
 * They take the board display lock internally. Because that lock is
 * recursive, they may also be called from within a ui_action_cb_t.
 */
#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief User actions raised by UI controls. */
typedef enum {
    UI_ACTION_WIFI_CONFIG,  /**< Wi-Fi button tapped; the UI opens its Wi-Fi screen itself. */
    UI_ACTION_MCP_TOGGLE,   /**< MCP button tapped: start the server if stopped, stop it if running. */
} ui_action_t;

/**
 * @brief Application handler for UI actions.
 *
 * Runs in the LVGL task with the display lock held, so it must return quickly:
 * do not block, sleep, or wait for network I/O here. Hand long work off to
 * another task (e.g. cmd_queue or an event loop) and report the outcome later
 * through the ui_set_*() functions.
 */
typedef void (*ui_action_cb_t)(ui_action_t action, void *user_ctx);

/**
 * @brief Builds the theme, the toolbar, and loads the home screen.
 *
 * Call once, after board_display_start(). The toolbar initially shows both
 * links as down.
 *
 * @param cb       Action handler (may be NULL to ignore actions).
 * @param user_ctx Opaque pointer forwarded to @p cb.
 * @return ESP_OK, or ESP_ERR_TIMEOUT if the display lock could not be taken.
 */
esp_err_t ui_init(ui_action_cb_t cb, void *user_ctx);

/**
 * @brief Updates the station (client) link shown on the left of the toolbar.
 *
 * @param connected true when associated and an IP has been obtained.
 * @param ssid      Network joined; NULL/empty is shown as "Not connected".
 * @param ip        Dotted IPv4 address; NULL/empty is shown as "-".
 * @param mac       Station MAC ("AA:BB:..."), shown even while down; NULL/empty hides it.
 */
void ui_set_sta(bool connected, const char *ssid, const char *ip, const char *mac);

/**
 * @brief Updates the soft-AP (own hotspot) shown on the right of the toolbar.
 *
 * @param active true while the access point is running.
 * @param ssid   Hotspot name; NULL/empty is shown as "Off".
 * @param ip     Gateway address clients use (typically 192.168.4.1).
 * @param mac    Soft-AP MAC (the BSSID clients see), shown even while off; NULL/empty hides it.
 */
void ui_set_ap(bool active, const char *ssid, const char *ip, const char *mac);

/**
 * @brief Reflects the MCP server state on the home screen button
 *        (play symbol / "Start MCP" vs. stop symbol / "Stop MCP") and shows
 *        the endpoint URL below the buttons.
 *
 * @param running true while the server is listening.
 * @param url     Endpoint clients should use (e.g. "http://10.0.0.5/mcp");
 *                NULL/empty while stopped or without an IP.
 */
void ui_set_mcp_running(bool running, const char *url);

#ifdef __cplusplus
}
#endif
