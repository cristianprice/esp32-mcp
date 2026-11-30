/**
 * @file ui_internal.h
 * @brief Glue shared by the UI compilation units; not visible outside the component.
 */
#pragma once

#include "ui.h"

/**
 * @brief Forwards a user action to the application callback registered in ui_init().
 *
 * Called by widgets from LVGL event handlers, i.e. in the LVGL task with the
 * display lock held. No-op if no callback was registered.
 */
void ui_emit_action(ui_action_t action);
