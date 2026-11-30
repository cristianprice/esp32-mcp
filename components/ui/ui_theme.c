/**
 * @file ui_theme.c
 * @brief Theme values and resolution-dependent metrics (see ui_theme.h).
 */
#include "ui_theme.h"
#include "esp_log.h"
#include "ui_toolbar.h"

static const char *TAG = "ui_theme";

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
#if LV_FONT_MONTSERRAT_20
#define FONT_TITLE (&lv_font_montserrat_20)
#else
#define FONT_TITLE FONT_CAPTION
#endif

static ui_theme_t s_theme;

void ui_theme_init(void)
{
    /* NULL = default display; resolution already reflects any rotation. */
    int32_t w = lv_display_get_horizontal_resolution(NULL);
    int32_t h = lv_display_get_vertical_resolution(NULL);
    int32_t short_side = LV_MIN(w, h);

    s_theme = (ui_theme_t) {
        /* Orange-on-black palette: high contrast on IPS panels, black pixels
         * keep the backlight glow low. Brightness of orange encodes state. */
        .bg = lv_color_hex(0x000000),
        .surface = lv_color_hex(0x000000),
        .text = lv_color_hex(0xFF8C00),
        .ok = lv_color_hex(0xFFB347),
        .off = lv_color_hex(0x7A4300),
        .primary = lv_color_hex(0xFF8C00),
        .danger = lv_color_hex(0xFF3B1F),
        .border_w = LV_MAX(2, short_side / 120),
        .font_symbol = FONT_SYMBOL,
        .font_caption = FONT_CAPTION,
        .font_title = FONT_TITLE,
        /* Scale spacing with the panel, but keep it touch-friendly on tiny screens. */
        .pad = LV_MAX(4, short_side / 40),
        /* Two buttons side by side (or stacked) always fit with room to spare. */
        .action_size = short_side * 2 / 5,
    };
    /* Pressed buttons flash a faint fill of their outline color. */
    s_theme.press_opa = LV_OPA_20;

    /*
     * Stock widgets (lists, text areas, switches, keyboard, tabs) take their
     * look from the LVGL default theme: switch it to dark mode with orange as
     * the primary color so they match the custom widgets. Must run before any
     * widget is created; styles are bound at creation time.
     */
    lv_theme_t *th = lv_theme_default_init(lv_display_get_default(), s_theme.primary,
                                           s_theme.danger, true, FONT_CAPTION);
    lv_display_set_theme(lv_display_get_default(), th);
    ESP_LOGI(TAG, "display %ldx%ld: pad %ld px, action button %ld px, symbol font %s", (long)w,
             (long)h, (long)s_theme.pad, (long)s_theme.action_size,
             FONT_SYMBOL == LV_FONT_DEFAULT ? "default (48 px disabled)" : "montserrat 48");
}

const ui_theme_t *ui_theme(void)
{
    return &s_theme;
}

void ui_theme_outline(lv_obj_t *obj, lv_color_t color)
{
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(obj, s_theme.press_opa, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(obj, color, 0);
    lv_obj_set_style_shadow_width(obj, 0, 0);
    lv_obj_set_style_border_width(obj, s_theme.border_w, 0);
    lv_obj_set_style_border_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(obj, color, 0);
    lv_obj_set_style_text_color(obj, color, 0);
    /* Disabled controls fall back to the muted color. */
    lv_obj_set_style_border_color(obj, s_theme.off, LV_STATE_DISABLED);
    lv_obj_set_style_text_color(obj, s_theme.off, LV_STATE_DISABLED);
}

lv_obj_t *ui_theme_screen_create(void)
{
    lv_obj_t *scr = lv_obj_create(NULL);  /* NULL parent = new screen */
    lv_obj_set_style_bg_color(scr, s_theme.bg, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(scr, s_theme.text, 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    /* Keep content clear of the toolbar drawn on the top layer. */
    lv_obj_set_style_pad_top(scr, ui_toolbar_height(), 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    return scr;
}
