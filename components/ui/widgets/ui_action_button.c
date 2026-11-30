/**
 * @file ui_action_button.c
 * @brief Square symbol + caption button (see ui_action_button.h).
 *
 * Outline style: transparent background, a border plus symbol and caption in
 * the button's state color; a faint fill of that color shows while pressed.
 */
#include "ui_action_button.h"
#include "ui_internal.h"
#include "ui_theme.h"
#include "esp_log.h"

static const char *TAG = "ui_btn";

/* Child layout of the button, relied on by ui_action_button_set():
 *   child 0 = symbol label, child 1 = caption label. */
enum { CHILD_SYMBOL = 0, CHILD_CAPTION = 1 };

/** LVGL click handler: the action id travels in the event user data. */
static void clicked_cb(lv_event_t *e)
{
    ui_action_t action = (ui_action_t)(uintptr_t)lv_event_get_user_data(e);
    ESP_LOGD(TAG, "clicked: action %d", (int)action);
    ui_emit_action(action);
}

lv_obj_t *ui_action_button_create(lv_obj_t *parent, const char *symbol, const char *caption,
                                  ui_action_t action)
{
    const ui_theme_t *t = ui_theme();
    int32_t size = t->action_size;

    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, size, size);
    lv_obj_set_style_radius(btn, size / 6, 0);
    /* Border only: drop the default theme's fill and shadow. */
    lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(btn, t->press_opa, LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_border_width(btn, t->border_w, 0);
    lv_obj_set_style_border_opa(btn, LV_OPA_COVER, 0);
    /* Stack symbol over caption, centered both ways. */
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(btn, size / 12, 0);
    /* The enum value is stored directly in the user-data pointer (no allocation). */
    lv_obj_add_event_cb(btn, clicked_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)action);

    lv_obj_t *sym = lv_label_create(btn);    /* CHILD_SYMBOL */
    lv_obj_set_style_text_font(sym, t->font_symbol, 0);
    lv_obj_t *cap = lv_label_create(btn);    /* CHILD_CAPTION */
    lv_obj_set_style_text_font(cap, t->font_caption, 0);

    ui_action_button_set(btn, symbol, caption, t->primary);
    return btn;
}

void ui_action_button_set(lv_obj_t *btn, const char *symbol, const char *caption, lv_color_t color)
{
    lv_label_set_text(lv_obj_get_child(btn, CHILD_SYMBOL), symbol);
    lv_label_set_text(lv_obj_get_child(btn, CHILD_CAPTION), caption);
    /* One color drives outline, labels and the pressed fill. */
    lv_obj_set_style_border_color(btn, color, 0);
    lv_obj_set_style_text_color(btn, color, 0);
    lv_obj_set_style_bg_color(btn, color, 0);
}
