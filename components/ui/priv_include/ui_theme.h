/**
 * @file ui_theme.h
 * @brief Colors, fonts, and resolution-dependent metrics shared by all screens.
 *
 * Nothing in the UI hard-codes pixel sizes: spacing and control sizes are
 * derived from the active display resolution in ui_theme_init(), so the same
 * code works on 320x480, 240x240, 800x480, etc.
 */
#pragma once

#include "lvgl.h"

typedef struct {
    lv_color_t bg;        /**< Screen background. */
    lv_color_t surface;   /**< Raised surfaces such as the toolbar. */
    lv_color_t text;      /**< Default text color. */
    lv_color_t ok;        /**< "Link up" / healthy state. */
    lv_color_t off;       /**< "Link down" / inactive state. */
    lv_color_t primary;   /**< Default action button outline/label color. */
    lv_color_t danger;    /**< Destructive/stop action color. */
    const lv_font_t *font_symbol;   /**< Large font for button symbols (falls back to the default font). */
    const lv_font_t *font_caption;  /**< Font for button captions and body text. */
    const lv_font_t *font_title;    /**< Font for screen titles. */
    int32_t border_w;     /**< Outline width of buttons and the toolbar underline (min 2 px). */
    lv_opa_t press_opa;   /**< Fill opacity of a button while pressed (otherwise transparent). */
    int32_t pad;          /**< Base spacing unit, about 1/40 of the shorter screen side (min 4 px). */
    int32_t action_size;  /**< Side length of a square action button (40 % of the shorter side). */
} ui_theme_t;

/**
 * @brief Computes the theme for the current default display.
 *
 * Must run with the display lock held, after the display has been registered
 * and before any widget is created.
 */
void ui_theme_init(void);

/** @brief Returns the theme computed by ui_theme_init(). Never NULL. */
const ui_theme_t *ui_theme(void);

/**
 * @brief Applies the outline button look: transparent body, border and text in
 *        @p color, a faint fill of @p color while pressed, no shadow.
 *
 * Works for any clickable object (lv_button, list buttons, ...). Call again
 * with another color to change state (e.g. start -> stop).
 */
void ui_theme_outline(lv_obj_t *obj, lv_color_t color);

/**
 * @brief Creates an empty screen in the theme colors whose content area starts
 *        below the toolbar (pad_top = ui_toolbar_height()). Not loaded.
 */
lv_obj_t *ui_theme_screen_create(void);
