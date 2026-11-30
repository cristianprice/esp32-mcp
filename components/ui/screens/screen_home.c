/**
 * @file screen_home.c
 * @brief Home screen (see screen_home.h).
 *
 * The area below the toolbar holds two action buttons in a wrapping flex row:
 * side by side when they fit (portrait 320x480, landscape panels), stacked
 * otherwise, always evenly spaced and vertically centered.
 */
#include "screen_home.h"
#include "ui_action_button.h"
#include "ui_theme.h"
#include "ui_toolbar.h"

static lv_obj_t *s_mcp_btn;  /**< Kept to toggle between start and stop. */

lv_obj_t *screen_home_create(void)
{
    const ui_theme_t *t = ui_theme();

    lv_obj_t *scr = lv_obj_create(NULL);  /* NULL parent = new screen */
    lv_obj_set_style_bg_color(scr, t->bg, 0);
    lv_obj_set_style_text_color(scr, t->text, 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    /* Keep content clear of the toolbar drawn on the top layer. */
    lv_obj_set_style_pad_top(scr, ui_toolbar_height(), 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    ui_action_button_create(scr, LV_SYMBOL_WIFI, "Wi-Fi", UI_ACTION_WIFI_CONFIG);
    s_mcp_btn = ui_action_button_create(scr, LV_SYMBOL_PLAY, "Start MCP", UI_ACTION_MCP_TOGGLE);
    return scr;
}

void screen_home_set_mcp_running(bool running)
{
    if (!s_mcp_btn) {
        return;
    }
    /* Running: offer "stop" in the danger color; stopped: offer "start". */
    ui_action_button_set(s_mcp_btn, running ? LV_SYMBOL_STOP : LV_SYMBOL_PLAY,
                         running ? "Stop MCP" : "Start MCP",
                         running ? ui_theme()->danger : ui_theme()->primary);
}
