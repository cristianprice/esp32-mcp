# Application ("main") component. PlatformIO maps src/ to the ESP-IDF main component.
# All .c files under src/ are compiled; as the main component it implicitly
# depends on every other component (board, ui, cmd_queue, ...).
FILE(GLOB_RECURSE app_sources ${CMAKE_SOURCE_DIR}/src/*.*)

idf_component_register(SRCS ${app_sources})
