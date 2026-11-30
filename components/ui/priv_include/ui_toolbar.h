/**
 * @file ui_toolbar.h
 * @brief Persistent Wi-Fi status toolbar (station link on the left, soft-AP on the right).
 *
 * The toolbar lives on LVGL's top layer, so it stays visible and keeps its
 * state when screens are switched. Screens reserve space for it by padding
 * their top edge by ui_toolbar_height().
 *
 * All functions require the display lock to be held by the caller.
 */
#pragma once

#include <stdbool.h>
#include "lvgl.h"

/** @brief Creates the toolbar with both links shown as down. Call once, after ui_theme_init(). */
void ui_toolbar_create(void);

/** @brief Height in pixels that screens must keep free at the top (0 before creation). */
int32_t ui_toolbar_height(void);

/** @brief See ui_set_sta(). */
void ui_toolbar_set_sta(bool connected, const char *ssid, const char *ip, const char *mac);

/** @brief See ui_set_ap(). */
void ui_toolbar_set_ap(bool active, const char *ssid, const char *ip, const char *mac);
