/**
 * @file screen_home.h
 * @brief Home screen: Wi-Fi configuration and MCP start/stop buttons.
 *
 * All functions require the display lock to be held by the caller.
 */
#pragma once

#include <stdbool.h>
#include "lvgl.h"

/**
 * @brief Builds the home screen (not loaded yet; pass it to lv_screen_load()).
 *
 * Requires the theme and the toolbar to exist, because the screen reserves
 * ui_toolbar_height() pixels at the top.
 */
lv_obj_t *screen_home_create(void);

/**
 * @brief Switches the MCP button between "Start" and "Stop" and shows the
 *        endpoint URL (hidden when NULL/empty). No-op before creation.
 */
void screen_home_set_mcp_running(bool running, const char *url);
