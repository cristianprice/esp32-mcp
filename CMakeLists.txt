cmake_minimum_required(VERSION 3.16.0)

# Board port selected per PlatformIO env via -DMCP_BOARD=<board> (see platformio.ini).
# Only boards/<board>/board is added, so other ports and their managed deps are not pulled in.
if(NOT DEFINED MCP_BOARD)
    set(MCP_BOARD waveshare_p4_lcd35)
endif()
set(MCP_BOARD_COMPONENT_DIR "${CMAKE_CURRENT_LIST_DIR}/boards/${MCP_BOARD}/board")
if(NOT EXISTS "${MCP_BOARD_COMPONENT_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "No board port for MCP_BOARD='${MCP_BOARD}' (expected ${MCP_BOARD_COMPONENT_DIR})")
endif()
list(APPEND EXTRA_COMPONENT_DIRS "${MCP_BOARD_COMPONENT_DIR}")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp32_mcp)
