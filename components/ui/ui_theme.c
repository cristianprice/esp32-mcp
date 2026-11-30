/**
 * @file ui_theme.c
 * @brief Theme values and resolution-dependent metrics (see ui_theme.h).
 */
#include "ui_theme.h"

/*
 * Fonts are enabled through Kconfig (sdkconfig.defaults). If a board build
 * disables a size, fall back to the default font instead of failing to link.
 * The built-in Montserrat fonts include the LV_SYMBOL_* glyphs.
 */
#if LV_FONT_MONTSERRAT_48
#define FONT_SYMBOL (&lv_font_montserrat_48)
#else
#define FONT_SYMBOL LV_FONT_DEFAULT
#endif
#if LV_FONT_MONTSERRAT_16
#define FONT_CAPTION (&lv_font_montserrat_16)
#else
#define FONT_CAPTION LV_FONT_DEFAULT
#endif

static ui_theme_t s_theme;

void ui_theme_init(void)
{
    /* NULL = default display; resolution already reflects any rotation. */
    int32_t w = lv_display_get_horizontal_resolution(NULL);
    int32_t h = lv_display_get_vertical_resolution(NULL);
    int32_t short_side = LV_MIN(w, h);

    s_theme = (ui_theme_t) {
        /* Dark palette: readable on small IPS panels and kind to the backlight. */
        .bg = lv_color_hex(0x101418),
        .surface = lv_color_hex(0x1E252C),
        .text = lv_color_hex(0xE6EAEE),
        .ok = lv_color_hex(0x3DDC84),
        .off = lv_color_hex(0x7A8590),
        .primary = lv_color_hex(0x2A6FDB),
        .danger = lv_color_hex(0xD9534F),
        .font_symbol = FONT_SYMBOL,
        .font_caption = FONT_CAPTION,
        /* Scale spacing with the panel, but keep it touch-friendly on tiny screens. */
        .pad = LV_MAX(4, short_side / 40),
        /* Two buttons side by side (or stacked) always fit with room to spare. */
        .action_size = short_side * 2 / 5,
    };
}

const ui_theme_t *ui_theme(void)
{
    return &s_theme;
}
