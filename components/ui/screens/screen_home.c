/**
 * @file screen_home.c
 * @brief Home screen (see screen_home.h).
 *
 * The area below the toolbar holds two action buttons in a wrapping flex row:
 * side by side when they fit (portrait 320x480, landscape panels), stacked
 * otherwise, always evenly spaced and vertically centered. A full-width label
 * under them shows the MCP endpoint URL while the server runs.
 */
#include "screen_home.h"
#include "ui_action_button.h"
#include "ui_theme.h"
#include "ui_toolbar.h"

static lv_obj_t *s_mcp_btn;  /**< Kept to toggle between start and stop. */
static lv_obj_t *s_url_lbl;  /**< MCP endpoint URL, hidden while stopped. */

lv_obj_t *screen_home_create(void)
{
    lv_obj_t *scr = ui_theme_screen_create();
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    ui_action_button_create(scr, LV_SYMBOL_WIFI, "Wi-Fi", UI_ACTION_WIFI_CONFIG);
    s_mcp_btn = ui_action_button_create(scr, LV_SYMBOL_PLAY, "Start MCP", UI_ACTION_MCP_TOGGLE);

    s_url_lbl = lv_label_create(scr);
    lv_obj_set_width(s_url_lbl, lv_pct(100));
    lv_obj_set_style_text_align(s_url_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_url_lbl, ui_theme()->font_caption, 0);
    lv_obj_set_style_text_color(s_url_lbl, ui_theme()->text, 0);
    lv_label_set_long_mode(s_url_lbl, LV_LABEL_LONG_WRAP);
    lv_label_set_text(s_url_lbl, "");
    lv_obj_add_flag(s_url_lbl, LV_OBJ_FLAG_HIDDEN);
    return scr;
}

void screen_home_set_mcp_running(bool running, const char *url)
{
    if (!s_mcp_btn) {
        return;
    }
    /* Running: offer "stop" in the danger color; stopped: offer "start". */
    ui_action_button_set(s_mcp_btn, running ? LV_SYMBOL_STOP : LV_SYMBOL_PLAY,
                         running ? "Stop MCP" : "Start MCP",
                         running ? ui_theme()->danger : ui_theme()->primary);
    if (url && url[0]) {
        lv_label_set_text_fmt(s_url_lbl, "MCP endpoint:\n%s", url);
        lv_obj_remove_flag(s_url_lbl, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_url_lbl, LV_OBJ_FLAG_HIDDEN);
    }
}
