/**
 * @file tools_internal.h
 * @brief Per-area registration functions used by mcp_tools.c.
 */
#pragma once

#include "esp_err.h"
#include "mcp_server.h"

esp_err_t tools_system_register(void);
esp_err_t tools_wifi_register(void);
esp_err_t tools_ui_register(void);
esp_err_t tools_gfx_register(void);
esp_err_t tools_events_register(void);
esp_err_t tools_display_register(void);
esp_err_t tools_camera_register(void);

/** Registers an array of tools, logging and returning the first failure. */
esp_err_t tools_register_array(const mcp_tool_t *tools, size_t count);
