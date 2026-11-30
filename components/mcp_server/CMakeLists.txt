# MCP server: Streamable HTTP transport + JSON-RPC 2.0 dispatch + tool registry.
#   mcp_http.c       esp_http_server endpoints (/mcp, /), PSRAM request/response buffers
#   mcp_rpc.c        JSON-RPC parsing, batches, initialize/ping/tools/list/tools/call
#   mcp_registry.c   tool registry, result builders, argument helpers (public API)
#   mcp_mem.c        PSRAM-preferring allocator and cJSON hooks
# Every request is executed through cmd_queue, so tool calls run one at a time
# in arrival order.
idf_component_register(SRCS "mcp_http.c" "mcp_rpc.c" "mcp_registry.c" "mcp_mem.c"
                       INCLUDE_DIRS "include"
                       PRIV_INCLUDE_DIRS "priv_include"
                       REQUIRES json
                       PRIV_REQUIRES esp_http_server cmd_queue esp_app_format esp_timer
                                     esp_hw_support heap log freertos mbedtls)
