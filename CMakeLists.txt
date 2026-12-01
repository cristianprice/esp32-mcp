# Top-level ESP-IDF project file (built through PlatformIO, framework = espidf).
#
# Component layout:
#   src/                      application ("main" component)
#   components/*              shared components, always built (board_api, ui, cmd_queue, ...)
#   boards/<board>/board/     board ports implementing board_api.h; exactly one is built
#
# Note: pioarduino re-runs CMake only when this file, src/CMakeLists.txt, sdkconfig*,
# or dependencies.lock change. After adding a new component directory, touch this file
# (or it will not be discovered).
cmake_minimum_required(VERSION 3.16.0)

# Board port selected per PlatformIO env via -DMCP_BOARD=<board> (see platformio.ini).
# Ports live outside components/ on purpose: ESP-IDF builds every directory under
# components/ automatically, whereas here only boards/<MCP_BOARD>/board is added, so other
# ports (and their managed dependencies, e.g. the P4-only Waveshare BSP) are never pulled in.
if(NOT DEFINED MCP_BOARD)
    set(MCP_BOARD waveshare_p4_lcd35)
endif()
set(MCP_BOARD_COMPONENT_DIR "${CMAKE_CURRENT_LIST_DIR}/boards/${MCP_BOARD}/board")
if(NOT EXISTS "${MCP_BOARD_COMPONENT_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "No board port for MCP_BOARD='${MCP_BOARD}' (expected ${MCP_BOARD_COMPONENT_DIR})")
endif()
list(APPEND EXTRA_COMPONENT_DIRS "${MCP_BOARD_COMPONENT_DIR}")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# Keep the reference P4 lock intact when resolving dependencies for another board.
if(NOT MCP_BOARD STREQUAL "waveshare_p4_lcd35")
    idf_build_set_property(DEPENDENCIES_LOCK "${CMAKE_CURRENT_LIST_DIR}/boards/${MCP_BOARD}/dependencies.lock")
endif()

# Workaround: esp_lvgl_adapter 0.6.4 display_bridge_common.c uses this macro on PPA targets (P4)
# without including lvgl_port_alignment.h. Same value as the header default (guarded by #ifndef),
# so it is harmless once the upstream include is fixed; remove it then.
idf_build_set_property(COMPILE_DEFINITIONS "LVGL_PORT_PPA_MAX_PENDING_TRANS=8" APPEND)

project(esp32_mcp)
