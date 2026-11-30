/**
 * @file ui_toolbar.c
 * @brief Wi-Fi status toolbar (see ui_toolbar.h).
 *
 * Layout (flex row, two equal columns):
 *
 *   +--------------------------------------------+
 *   | <wifi> MyHotspot          AP ESP32-MCP      |
 *   | 192.168.1.42                    192.168.4.1 |
 *   | 7C:2C:67:12:1A:2A         7C:2C:67:12:1A:2B |
 *   +--------------------------------------------+
 *
 * Line 1: link name, green when up and grey when down.
 * Line 2: the device's current IP address on that interface ("-" if none).
 * Line 3: the interface MAC address, always shown (identifies the device
 *         in router DHCP tables even before an IP is assigned).
 * Long texts are truncated with "..." so the bar height never changes.
 */
#include "ui_toolbar.h"
#include "ui_theme.h"

/** Labels of one link column (station or AP). */
typedef struct {
    lv_obj_t *title; /**< Symbol/prefix + SSID (or the "down" text). */
    lv_obj_t *ip;    /**< IP address or "-". */
    lv_obj_t *mac;   /**< Interface MAC (dimmed). */
} link_view_t;

static lv_obj_t *s_bar;
static link_view_t s_sta;  /**< Left column: station link to an external hotspot. */
static link_view_t s_ap;   /**< Right column: our own soft-AP. */

/** Creates one three-line column that grows to share the toolbar width equally. */
static void link_view_create(lv_obj_t *parent, link_view_t *view, lv_text_align_t align)
{
    lv_obj_t *col = lv_obj_create(parent);
    lv_obj_remove_style_all(col);  /* plain transparent container, no border/padding */
    lv_obj_set_height(col, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(col, 2, 0);

    view->title = lv_label_create(col);
    view->ip = lv_label_create(col);
    view->mac = lv_label_create(col);
    lv_obj_t *labels[] = {view->title, view->ip, view->mac};
    for (int i = 0; i < 3; i++) {
        /* Fixed width + DOTS keeps long SSIDs on one line. */
        lv_obj_set_width(labels[i], lv_pct(100));
        lv_label_set_long_mode(labels[i], LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_style_text_align(labels[i], align, 0);
    }
    lv_obj_set_style_text_color(view->ip, ui_theme()->text, 0);
    /* Secondary information: same font, muted color. */
    lv_obj_set_style_text_color(view->mac, ui_theme()->off, 0);
    lv_label_set_text(view->mac, "");
}

/**
 * Renders a link state into its column.
 *
 * @param prefix    Shown before the name (symbol or short tag).
 * @param up        Link state; selects the title color.
 * @param name      SSID shown while up (NULL/empty falls back to down_text).
 * @param ip        Address shown while up (NULL/empty shows "-").
 * @param mac       Interface MAC, shown regardless of @p up (NULL/empty: blank line).
 * @param down_text Text shown instead of the SSID while down.
 */
static void link_view_update(link_view_t *view, const char *prefix, bool up, const char *name,
                             const char *ip, const char *mac, const char *down_text)
{
    if (!view->title) {
        return; /* toolbar not created yet */
    }
    lv_obj_set_style_text_color(view->title, up ? ui_theme()->ok : ui_theme()->off, 0);
    lv_label_set_text_fmt(view->title, "%s %s", prefix, (up && name && *name) ? name : down_text);
    lv_label_set_text(view->ip, (up && ip && *ip) ? ip : "-");
    lv_label_set_text(view->mac, mac ? mac : "");
}

void ui_toolbar_create(void)
{
    const ui_theme_t *t = ui_theme();

    /* Top layer: drawn above every screen and unaffected by lv_screen_load(). */
    s_bar = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_bar);
    lv_obj_set_size(s_bar, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_align(s_bar, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_bg_color(s_bar, t->surface, 0);
    lv_obj_set_style_bg_opa(s_bar, LV_OPA_COVER, 0);
    /* Orange underline separates the toolbar from the black content area. */
    lv_obj_set_style_border_side(s_bar, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(s_bar, t->border_w, 0);
    lv_obj_set_style_border_color(s_bar, t->primary, 0);
    lv_obj_set_style_pad_all(s_bar, t->pad, 0);
    lv_obj_set_style_pad_column(s_bar, t->pad * 2, 0);
    lv_obj_set_flex_flow(s_bar, LV_FLEX_FLOW_ROW);

    link_view_create(s_bar, &s_sta, LV_TEXT_ALIGN_LEFT);
    link_view_create(s_bar, &s_ap, LV_TEXT_ALIGN_RIGHT);
    ui_toolbar_set_sta(false, NULL, NULL, NULL);
    ui_toolbar_set_ap(false, NULL, NULL, NULL);

    /* Resolve LV_SIZE_CONTENT now so ui_toolbar_height() is valid for screen layout. */
    lv_obj_update_layout(s_bar);
}

int32_t ui_toolbar_height(void)
{
    return s_bar ? lv_obj_get_height(s_bar) : 0;
}

void ui_toolbar_set_sta(bool connected, const char *ssid, const char *ip, const char *mac)
{
    link_view_update(&s_sta, LV_SYMBOL_WIFI, connected, ssid, ip, mac, "Not connected");
}

void ui_toolbar_set_ap(bool active, const char *ssid, const char *ip, const char *mac)
{
    link_view_update(&s_ap, "AP", active, ssid, ip, mac, "Off");
}
