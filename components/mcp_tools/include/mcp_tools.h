/**
 * @file mcp_tools.h
 * @brief Registers every built-in MCP tool with the server.
 */
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Registers all tools and sets the server instructions text.
 *
 * Call once at boot, after board_get_caps() is usable and before (or after)
 * mcp_server_start(). Failures of individual tools are logged and skipped.
 *
 * @return ESP_OK if every tool was registered, the first error otherwise.
 */
esp_err_t mcp_tools_register_all(void);

#ifdef __cplusplus
}
#endif
