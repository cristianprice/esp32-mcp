/**
 * @file ui_internal.h
 * @brief Glue shared by the UI compilation units; not visible outside the component.
 */
#pragma once

#include "lvgl.h"
#include "ui.h"

/**
 * @brief Forwards a user action to the application callback registered in ui_init().
 *
 * Called by widgets from LVGL event handlers, i.e. in the LVGL task with the
 * display lock held. No-op if no callback was registered.
 */
void ui_emit_action(ui_action_t action);

/**
 * @brief Takes the display lock for code running outside LVGL event handlers
 *        (e.g. Wi-Fi scan results delivered from the Wi-Fi manager task).
 *
 * The lock is recursive. Returns false if it could not be taken.
 */
bool ui_lock(void);

/** @brief Releases a lock taken with ui_lock(). */
void ui_unlock(void);

/** @brief Opens the Wi-Fi configuration screen (slides in). Lock must be held. */
void ui_show_wifi(void);

/** @brief Returns to the home screen, deleting the current screen. Lock must be held. */
void ui_show_home(void);

/** The persistent home screen (never deleted). */
lv_obj_t *ui_home_screen(void);

/** Restores display settings before theme/screens are created; display lock held. */
void ui_display_restore(void);
