/**
 * @file ui_action_button.h
 * @brief Reusable square button with a large symbol above a caption.
 *
 * Used for the home screen tiles. The size comes from the theme, so buttons
 * scale with the display. Clicking emits a ui_action_t to the application.
 *
 * All functions require the display lock to be held by the caller.
 */
#pragma once

#include "lvgl.h"
#include "ui.h"

/**
 * @brief Creates an action button.
 *
 * @param parent  Container to add the button to.
 * @param symbol  Symbol text, typically an LV_SYMBOL_* constant.
 * @param caption Short label shown under the symbol.
 * @param action  Action emitted (via ui_emit_action()) when clicked.
 * @return The button object.
 */
lv_obj_t *ui_action_button_create(lv_obj_t *parent, const char *symbol, const char *caption,
                                  ui_action_t action);

/**
 * @brief Changes the symbol, caption, and outline/label color of an existing action button.
 *
 * Used for stateful buttons such as MCP start/stop.
 */
void ui_action_button_set(lv_obj_t *btn, const char *symbol, const char *caption, lv_color_t color);
