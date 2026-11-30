/**
 * @file screen_wifi.h
 * @brief Wi-Fi configuration screen.
 *
 * Two tabs, matching the two exclusive Wi-Fi modes:
 *   - "Join": current station state, a scan list of nearby networks, a
 *     password prompt with an on-screen keyboard, and "Forget".
 *   - "Hotspot": a switch selecting soft-AP mode (on) or station mode (off),
 *     the hotspot name/password/IP/client count, and an editor for the name
 *     and password.
 *
 * Changes are handed to wifi_manager_configure()/forget(), which apply them
 * asynchronously; the screen updates when the resulting status arrives
 * through screen_wifi_refresh().
 *
 * The screen is created on demand and deleted when the user goes back, so it
 * costs no memory while closed. All functions require the display lock.
 */
#pragma once

#include <stdbool.h>
#include "lvgl.h"

/**
 * @brief Builds the screen (not loaded) and starts a network scan.
 *
 * Requires the theme and the toolbar to exist. Only one instance may exist
 * at a time; check screen_wifi_is_open() first.
 */
lv_obj_t *screen_wifi_create(void);

/** @brief True while the screen exists (between create and deletion). */
bool screen_wifi_is_open(void);

/** @brief Re-reads Wi-Fi status/config and updates the labels. No-op while closed. */
void screen_wifi_refresh(void);
