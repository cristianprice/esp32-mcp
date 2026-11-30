# Ordered (FIFO) command execution on a single worker task, used by the HTTP/MCP transport.
idf_component_register(SRCS "cmd_queue.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES freertos log esp_timer)
