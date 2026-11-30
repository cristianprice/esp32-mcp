/**
 * @file screen_wifi.c
 * @brief Wi-Fi configuration screen (see screen_wifi.h).
 *
 * Layout (content area below the toolbar):
 *
 *   [<]  Wi-Fi                        <- header: back button + title
 *   [ Join ][ Hotspot ]               <- tab bar
 *   ...tab content...
 *   (toast)                           <- transient messages, bottom
 *
 * A full-content overlay with text areas and an on-screen keyboard is used
 * for the network password and for editing the hotspot name/password.
 *
 * Threading: everything runs in the LVGL task with the display lock held,
 * except scan_done_cb(), which the Wi-Fi manager calls from its own task; it
 * takes the lock itself and uses a generation counter to ignore results that
 * arrive after the screen that requested them was closed.
 */
#include "screen_wifi.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "ui_internal.h"
#include "ui_theme.h"
#include "wifi_manager.h"

static const char *TAG = "ui_wifi";

#define MAX_LISTED_APS 20    /**< Scan results shown (strongest first). */
#define TOAST_MS       3500  /**< How long a toast message stays visible. */

/** What the overlay editor is currently used for. */
typedef enum {
    EDIT_JOIN,     /**< Password for s.join_ssid. */
    EDIT_HOTSPOT,  /**< Hotspot name + password. */
} edit_kind_t;

/** All widgets and state of the (single) screen instance. Zeroed on deletion. */
static struct {
    lv_obj_t *scr;
    /* Join tab */
    lv_obj_t *sta_status;    /**< Current station state, multi-line. */
    lv_obj_t *scan_btn;
    lv_obj_t *forget_btn;
    lv_obj_t *list;          /**< Scan results. */
    wifi_mgr_ap_info_t *aps; /**< Copy of the listed results (list items index into it). */
    size_t n_aps;
    bool scanning;
    /* Hotspot tab */
    lv_obj_t *ap_switch;
    lv_obj_t *ap_info;
    /* Overlay editor */
    lv_obj_t *overlay;
    lv_obj_t *ta_name;       /**< Hotspot name (EDIT_HOTSPOT only). */
    lv_obj_t *ta_pass;
    lv_obj_t *kb;
    edit_kind_t edit_kind;
    char join_ssid[WIFI_MGR_SSID_MAX + 1];
    /* Toast */
    lv_obj_t *toast;
    lv_timer_t *toast_timer;
    bool leaving;            /**< Back pressed; ignore further input during the slide-out. */
} s;

/** Incremented per screen instance; travels as scan callback context. */
static uint32_t s_gen;

/* ---- Small helpers ----------------------------------------------------- */

static void toast_hide_cb(lv_timer_t *t)
{
    (void)t;
    s.toast_timer = NULL;  /* repeat count 1: LVGL deletes the timer after this call */
    if (s.toast) {
        lv_obj_add_flag(s.toast, LV_OBJ_FLAG_HIDDEN);
    }
}

/** Shows a short message at the bottom of the screen for TOAST_MS. */
static void toast(const char *fmt, ...)
{
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    ESP_LOGI(TAG, "toast: %s", buf);

    lv_label_set_text(s.toast, buf);
    lv_obj_remove_flag(s.toast, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s.toast);
    if (s.toast_timer) {
        lv_timer_reset(s.toast_timer);
    } else {
        s.toast_timer = lv_timer_create(toast_hide_cb, TOAST_MS, NULL);
        lv_timer_set_repeat_count(s.toast_timer, 1);
    }
}

/** Outline button with a symbol and optional text, e.g. "<refresh> Scan". */
static lv_obj_t *small_button(lv_obj_t *parent, const char *symbol, const char *text, lv_event_cb_t cb)
{
    const ui_theme_t *t = ui_theme();
    lv_obj_t *btn = lv_button_create(parent);
    ui_theme_outline(btn, t->primary);
    lv_obj_set_style_radius(btn, t->pad, 0);
    lv_obj_set_style_pad_hor(btn, t->pad * 2, 0);
    lv_obj_set_style_pad_ver(btn, t->pad, 0);
    lv_obj_t *lbl = lv_label_create(btn);
    lv_obj_set_style_text_font(lbl, t->font_caption, 0);
    if (text) {
        lv_label_set_text_fmt(lbl, "%s %s", symbol, text);
    } else {
        lv_label_set_text(lbl, symbol);
    }
    lv_obj_center(lbl);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
    return btn;
}

/** Changes the text of a button created by small_button(). */
static void small_button_set(lv_obj_t *btn, const char *symbol, const char *text)
{
    lv_label_set_text_fmt(lv_obj_get_child(btn, 0), "%s %s", symbol, text);
}

/** Transparent flex container without the theme's background/border. */
static lv_obj_t *plain_box(lv_obj_t *parent, lv_flex_flow_t flow)
{
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(box, flow);
    lv_obj_set_style_pad_gap(box, ui_theme()->pad, 0);
    return box;
}

/** Wrapping label spanning the parent width. */
static lv_obj_t *text_label(lv_obj_t *parent, lv_color_t color)
{
    lv_obj_t *lbl = lv_label_create(parent);
    lv_obj_set_width(lbl, lv_pct(100));
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(lbl, ui_theme()->font_caption, 0);
    lv_obj_set_style_text_color(lbl, color, 0);
    return lbl;
}

/** Readable reason for a configure()/forget()/scan() error. */
static const char *err_text(esp_err_t err)
{
    switch (err) {
    case ESP_ERR_INVALID_ARG:
        return "invalid name or password";
    case ESP_ERR_INVALID_STATE:
        return "Wi-Fi not ready";
    case ESP_ERR_TIMEOUT:
        return "Wi-Fi busy, try again";
    default:
        return esp_err_to_name(err);
    }
}

/* ---- Applying changes -------------------------------------------------- */

/** Switches to station mode with the given network (saved). */
static void do_join(const char *ssid, const char *pass)
{
    size_t pl = strlen(pass);
    if (pl > 0 && pl < WIFI_MGR_PASS_MIN) {
        toast("Password must be at least %d characters", WIFI_MGR_PASS_MIN);
        return;
    }
    wifi_mgr_config_t cfg;
    wifi_mgr_status_t st;
    wifi_manager_get_config(&cfg);
    wifi_manager_get_status(&st);
    /* Re-applying the active network would only drop and rebuild the link. */
    if (st.sta_connected && strcmp(cfg.sta_ssid, ssid) == 0 && strcmp(cfg.sta_pass, pass) == 0) {
        memset(&cfg, 0, sizeof(cfg));
        toast("Already connected to %s", ssid);
        return;
    }
    bool was_ap = cfg.mode == WIFI_MGR_MODE_AP;
    snprintf(cfg.sta_ssid, sizeof(cfg.sta_ssid), "%s", ssid);
    snprintf(cfg.sta_pass, sizeof(cfg.sta_pass), "%s", pass);
    cfg.mode = WIFI_MGR_MODE_STA;
    ESP_LOGI(TAG, "join '%s' (%s)", ssid, pl ? "password" : "open");
    esp_err_t err = wifi_manager_configure(&cfg, true, 0);
    memset(&cfg, 0, sizeof(cfg));
    if (err != ESP_OK) {
        toast("Cannot join: %s", err_text(err));
    } else {
        toast("Joining %s...%s", ssid, was_ap ? "\nHotspot turned off." : "");
    }
}

/** Saves a new hotspot name/password (mode unchanged). */
static void do_save_hotspot(const char *name, const char *pass)
{
    if (!name[0]) {
        toast("Hotspot name cannot be empty");
        return;
    }
    if (strlen(pass) < WIFI_MGR_PASS_MIN) {
        toast("Hotspot password needs %d+ characters", WIFI_MGR_PASS_MIN);
        return;
    }
    wifi_mgr_config_t cfg;
    wifi_manager_get_config(&cfg);
    snprintf(cfg.ap_ssid, sizeof(cfg.ap_ssid), "%s", name);
    snprintf(cfg.ap_pass, sizeof(cfg.ap_pass), "%s", pass);
    ESP_LOGI(TAG, "save hotspot '%s'", name);
    esp_err_t err = wifi_manager_configure(&cfg, true, 0);
    if (err != ESP_OK) {
        toast("Cannot save: %s", err_text(err));
    } else {
        toast("Hotspot settings saved");
    }
}

/* ---- Overlay editor ---------------------------------------------------- */

static void overlay_close(void)
{
    if (s.overlay) {
        /* Deferred: we are usually inside an event of one of its children. */
        lv_obj_delete_async(s.overlay);
        s.overlay = s.ta_name = s.ta_pass = s.kb = NULL;
    }
}

static void overlay_ok(void)
{
    if (!s.overlay) {
        return;
    }
    /* Copy before closing: the text areas are deleted with the overlay. */
    char pass[WIFI_MGR_PASS_MAX + 1];
    snprintf(pass, sizeof(pass), "%s", lv_textarea_get_text(s.ta_pass));
    if (s.edit_kind == EDIT_JOIN) {
        overlay_close();
        do_join(s.join_ssid, pass);
    } else {
        char name[WIFI_MGR_SSID_MAX + 1];
        snprintf(name, sizeof(name), "%s", lv_textarea_get_text(s.ta_name));
        overlay_close();
        do_save_hotspot(name, pass);
    }
}

static void overlay_ok_cb(lv_event_t *e) { overlay_ok(); }
static void overlay_cancel_cb(lv_event_t *e) { overlay_close(); }

/** Keyboard: the check key confirms, the keyboard/close key cancels. */
static void kb_event_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_READY) {
        overlay_ok();
    } else {
        overlay_close();
    }
}

/** Typing goes to whichever text area was tapped last. */
static void ta_focus_cb(lv_event_t *e)
{
    if (s.kb) {
        lv_keyboard_set_textarea(s.kb, lv_event_get_target_obj(e));
    }
}

/** Eye button: toggles password masking. */
static void eye_cb(lv_event_t *e)
{
    if (!s.ta_pass) {
        return;
    }
    bool masked = !lv_textarea_get_password_mode(s.ta_pass);
    lv_textarea_set_password_mode(s.ta_pass, masked);
    lv_label_set_text(lv_obj_get_child(lv_event_get_target_obj(e), 0),
                      masked ? LV_SYMBOL_EYE_OPEN : LV_SYMBOL_EYE_CLOSE);
}

static lv_obj_t *add_textarea(lv_obj_t *parent, const char *placeholder, uint32_t max_len)
{
    lv_obj_t *ta = lv_textarea_create(parent);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_max_length(ta, max_len);
    lv_textarea_set_placeholder_text(ta, placeholder);
    lv_obj_set_style_bg_color(ta, ui_theme()->bg, 0);
    lv_obj_set_style_border_color(ta, ui_theme()->off, 0);
    lv_obj_set_style_border_color(ta, ui_theme()->primary, LV_STATE_FOCUSED);
    lv_obj_add_event_cb(ta, ta_focus_cb, LV_EVENT_FOCUSED, NULL);
    return ta;
}

/**
 * Opens the editor overlay over the tab content.
 *
 * @param title       Heading text.
 * @param name        Initial hotspot name; NULL hides the name field.
 * @param pass        Initial password text.
 * @param mask        Start with the password masked.
 */
static void overlay_open(edit_kind_t kind, const char *title, const char *name, const char *pass,
                         bool mask)
{
    const ui_theme_t *t = ui_theme();
    overlay_close();
    s.edit_kind = kind;

    s.overlay = lv_obj_create(s.scr);
    lv_obj_remove_style_all(s.overlay);
    /* Floating: not part of the screen's flex layout, covers the content area. */
    lv_obj_add_flag(s.overlay, LV_OBJ_FLAG_FLOATING);
    lv_obj_set_size(s.overlay, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(s.overlay, t->bg, 0);
    lv_obj_set_style_bg_opa(s.overlay, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s.overlay, t->pad, 0);
    lv_obj_set_style_pad_row(s.overlay, t->pad, 0);
    lv_obj_set_flex_flow(s.overlay, LV_FLEX_FLOW_COLUMN);
    lv_obj_remove_flag(s.overlay, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *head = text_label(s.overlay, t->text);
    lv_obj_set_style_text_font(head, t->font_title, 0);
    lv_label_set_text(head, title);

    if (name) {
        s.ta_name = add_textarea(s.overlay, "Hotspot name", WIFI_MGR_SSID_MAX);
        lv_obj_set_width(s.ta_name, lv_pct(100));
        lv_textarea_set_text(s.ta_name, name);
    }

    /* Password field with an eye toggle on its right. */
    lv_obj_t *row = plain_box(s.overlay, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s.ta_pass = add_textarea(row, "Password", WIFI_MGR_PASS_MAX);
    lv_obj_set_flex_grow(s.ta_pass, 1);
    lv_textarea_set_text(s.ta_pass, pass);
    lv_textarea_set_password_mode(s.ta_pass, mask);
    small_button(row, mask ? LV_SYMBOL_EYE_OPEN : LV_SYMBOL_EYE_CLOSE, NULL, eye_cb);

    lv_obj_t *btns = plain_box(s.overlay, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btns, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    small_button(btns, LV_SYMBOL_CLOSE, "Cancel", overlay_cancel_cb);
    small_button(btns, LV_SYMBOL_OK, kind == EDIT_JOIN ? "Connect" : "Save", overlay_ok_cb);

    /* Keyboard fills the remaining height (about half the screen in portrait). */
    s.kb = lv_keyboard_create(s.overlay);
    lv_obj_set_width(s.kb, lv_pct(100));
    lv_obj_set_flex_grow(s.kb, 1);
    lv_obj_set_style_bg_color(s.kb, t->bg, 0);
    lv_obj_set_style_text_color(s.kb, t->text, LV_PART_ITEMS);
    lv_obj_add_event_cb(s.kb, kb_event_cb, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(s.kb, kb_event_cb, LV_EVENT_CANCEL, NULL);

    lv_obj_t *first = s.ta_name ? s.ta_name : s.ta_pass;
    lv_keyboard_set_textarea(s.kb, first);
    lv_obj_add_state(first, LV_STATE_FOCUSED);
}

/* ---- Join tab ---------------------------------------------------------- */

static void scan_done_cb(const wifi_mgr_ap_info_t *aps, size_t count, esp_err_t err, void *ctx);

static void start_scan(void)
{
    esp_err_t err = wifi_manager_scan(scan_done_cb, (void *)(uintptr_t)s_gen);
    if (err != ESP_OK) {
        toast("Scan failed: %s", err_text(err));
        return;
    }
    s.scanning = true;
    lv_obj_add_state(s.scan_btn, LV_STATE_DISABLED);
    small_button_set(s.scan_btn, LV_SYMBOL_REFRESH, "Scanning...");
}

static void scan_btn_cb(lv_event_t *e)
{
    if (!s.leaving && !s.scanning) {
        start_scan();
    }
}

static void forget_btn_cb(lv_event_t *e)
{
    if (s.leaving) {
        return;
    }
    wifi_mgr_config_t cfg;
    wifi_manager_get_config(&cfg);
    esp_err_t err = wifi_manager_forget(0);
    if (err != ESP_OK) {
        toast("Cannot forget: %s", err_text(err));
    } else {
        toast("Forgot %s.\nHotspot turned on.", cfg.sta_ssid);
    }
}

/** A network in the scan list was tapped; the user data is its index in s.aps. */
static void ap_item_cb(lv_event_t *e)
{
    size_t i = (size_t)(uintptr_t)lv_event_get_user_data(e);
    if (s.leaving || i >= s.n_aps) {
        return;
    }
    const wifi_mgr_ap_info_t *ap = &s.aps[i];
    snprintf(s.join_ssid, sizeof(s.join_ssid), "%s", ap->ssid);
    if (ap->auth == WIFI_AUTH_OPEN) {
        do_join(ap->ssid, "");
        return;
    }
    /* Pre-fill the saved password when re-joining the saved network. */
    wifi_mgr_config_t cfg;
    wifi_manager_get_config(&cfg);
    const char *pass = strcmp(cfg.sta_ssid, ap->ssid) == 0 ? cfg.sta_pass : "";
    char title[64];
    snprintf(title, sizeof(title), "Join %s", ap->ssid);
    overlay_open(EDIT_JOIN, title, NULL, pass, true);
    memset(&cfg, 0, sizeof(cfg));  /* do not leave the password on the stack */
}

/** Fills the list from s.aps. */
static void list_render(void)
{
    const ui_theme_t *t = ui_theme();
    wifi_mgr_status_t st;
    wifi_manager_get_status(&st);

    lv_obj_clean(s.list);
    if (s.n_aps == 0) {
        lv_list_add_text(s.list, "No networks found");
        return;
    }
    for (size_t i = 0; i < s.n_aps; i++) {
        const wifi_mgr_ap_info_t *ap = &s.aps[i];
        bool current = st.sta_connected && strcmp(st.sta_ssid, ap->ssid) == 0;
        char txt[80];
        snprintf(txt, sizeof(txt), "%s%s\n%d dBm, ch %u, %s", current ? LV_SYMBOL_OK " " : "",
                 ap->ssid, ap->rssi, (unsigned)ap->channel,
                 ap->auth == WIFI_AUTH_OPEN ? "open" : "secured");
        lv_obj_t *btn = lv_list_add_button(s.list, LV_SYMBOL_WIFI, txt);
        lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(btn, t->primary, LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(btn, t->press_opa, LV_STATE_PRESSED);
        lv_obj_set_style_text_color(btn, current ? t->ok : t->text, 0);
        lv_obj_set_style_border_color(btn, t->off, 0);
        /* Scrolling labels are distracting in a list; long SSIDs get "...". */
        lv_obj_t *lbl = lv_obj_get_child(btn, -1);
        lv_label_set_long_mode(lbl, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_add_event_cb(btn, ap_item_cb, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
    }
}

/**
 * Scan result from the Wi-Fi manager task. @p aps is only valid during the
 * call, so it is copied under the display lock.
 */
static void scan_done_cb(const wifi_mgr_ap_info_t *aps, size_t count, esp_err_t err, void *ctx)
{
    if (!ui_lock()) {
        return;
    }
    if (!s.scr || (uint32_t)(uintptr_t)ctx != s_gen) {
        ESP_LOGD(TAG, "scan result for a closed screen ignored");
        ui_unlock();
        return;
    }
    s.scanning = false;
    lv_obj_remove_state(s.scan_btn, LV_STATE_DISABLED);
    small_button_set(s.scan_btn, LV_SYMBOL_REFRESH, "Scan");

    free(s.aps);
    s.aps = NULL;
    s.n_aps = 0;
    if (err != ESP_OK) {
        lv_obj_clean(s.list);
        lv_list_add_text(s.list, "Scan failed");
        toast("Scan failed: %s", err_text(err));
    } else {
        size_t n = count < MAX_LISTED_APS ? count : MAX_LISTED_APS;
        if (n) {
            s.aps = malloc(n * sizeof(*s.aps));
            if (s.aps) {
                memcpy(s.aps, aps, n * sizeof(*s.aps));
                s.n_aps = n;
            }
        }
        ESP_LOGI(TAG, "listing %u of %u networks", (unsigned)s.n_aps, (unsigned)count);
        list_render();
    }
    ui_unlock();
}

static void join_tab_create(lv_obj_t *tab)
{
    const ui_theme_t *t = ui_theme();
    lv_obj_set_flex_flow(tab, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(tab, t->pad, 0);
    lv_obj_set_style_pad_row(tab, t->pad, 0);
    lv_obj_remove_flag(tab, LV_OBJ_FLAG_SCROLLABLE);  /* the list scrolls instead */

    s.sta_status = text_label(tab, t->text);

    lv_obj_t *row = plain_box(tab, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    s.scan_btn = small_button(row, LV_SYMBOL_REFRESH, "Scan", scan_btn_cb);
    s.forget_btn = small_button(row, LV_SYMBOL_TRASH, "Forget", forget_btn_cb);

    s.list = lv_list_create(tab);
    lv_obj_set_width(s.list, lv_pct(100));
    lv_obj_set_flex_grow(s.list, 1);
    lv_obj_set_style_bg_color(s.list, t->bg, 0);
    lv_obj_set_style_border_color(s.list, t->off, 0);
    lv_obj_set_style_border_width(s.list, 1, 0);
    lv_obj_set_style_pad_all(s.list, 0, 0);
    lv_list_add_text(s.list, "Scanning...");
}

/* ---- Hotspot tab ------------------------------------------------------- */

/**
 * Hotspot switch: on = soft-AP mode, off = station mode with the saved network.
 * Refused when no network is saved, since the device would be unreachable.
 */
static void ap_switch_cb(lv_event_t *e)
{
    bool on = lv_obj_has_state(s.ap_switch, LV_STATE_CHECKED);
    wifi_mgr_config_t cfg;
    wifi_manager_get_config(&cfg);
    if (!on && !cfg.sta_ssid[0]) {
        lv_obj_add_state(s.ap_switch, LV_STATE_CHECKED);
        toast("Join a network first (Join tab)");
        return;
    }
    cfg.mode = on ? WIFI_MGR_MODE_AP : WIFI_MGR_MODE_STA;
    ESP_LOGI(TAG, "hotspot switch -> %s", on ? "on (ap)" : "off (sta)");
    esp_err_t err = wifi_manager_configure(&cfg, true, 0);
    memset(&cfg, 0, sizeof(cfg));
    if (err != ESP_OK) {
        toast("Cannot switch: %s", err_text(err));
        screen_wifi_refresh();  /* restore the switch to the real state */
    } else if (on) {
        toast("Hotspot on.\nStation disconnected.");
    } else {
        toast("Hotspot off.\nJoining saved network...");
    }
}

static void ap_edit_cb(lv_event_t *e)
{
    if (s.leaving) {
        return;
    }
    wifi_mgr_config_t cfg;
    wifi_manager_get_config(&cfg);
    overlay_open(EDIT_HOTSPOT, "Hotspot settings", cfg.ap_ssid, cfg.ap_pass, false);
    memset(&cfg, 0, sizeof(cfg));
}

static void hotspot_tab_create(lv_obj_t *tab)
{
    const ui_theme_t *t = ui_theme();
    lv_obj_set_flex_flow(tab, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(tab, t->pad, 0);
    lv_obj_set_style_pad_row(tab, t->pad * 2, 0);

    lv_obj_t *row = plain_box(tab, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *lbl = lv_label_create(row);
    lv_obj_set_style_text_font(lbl, t->font_title, 0);
    lv_label_set_text(lbl, "Hotspot");
    s.ap_switch = lv_switch_create(row);
    lv_obj_add_event_cb(s.ap_switch, ap_switch_cb, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *hint = text_label(tab, t->off);
    lv_label_set_text(hint, "On: the device creates its own network.\n"
                            "Off: it joins the saved network instead.");

    s.ap_info = text_label(tab, t->text);

    small_button(tab, LV_SYMBOL_EDIT, "Edit name / password", ap_edit_cb);
}

/* ---- Screen ------------------------------------------------------------ */

static void back_cb(lv_event_t *e)
{
    if (s.leaving) {
        return;
    }
    s.leaving = true;
    overlay_close();
    ui_show_home();
}

/** Screen deleted (after the slide-out): release everything. */
static void scr_delete_cb(lv_event_t *e)
{
    ESP_LOGI(TAG, "closed");
    if (s.toast_timer) {
        lv_timer_delete(s.toast_timer);
    }
    free(s.aps);
    memset(&s, 0, sizeof(s));
    s_gen++;  /* invalidates a scan still in flight */
}

bool screen_wifi_is_open(void)
{
    return s.scr != NULL;
}

lv_obj_t *screen_wifi_create(void)
{
    const ui_theme_t *t = ui_theme();
    memset(&s, 0, sizeof(s));
    s_gen++;

    s.scr = ui_theme_screen_create();
    lv_obj_set_flex_flow(s.scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_add_event_cb(s.scr, scr_delete_cb, LV_EVENT_DELETE, NULL);

    /* Header: back button + title. */
    lv_obj_t *head = plain_box(s.scr, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_all(head, t->pad, 0);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    small_button(head, LV_SYMBOL_LEFT, NULL, back_cb);
    lv_obj_t *title = lv_label_create(head);
    lv_obj_set_style_text_font(title, t->font_title, 0);
    lv_label_set_text(title, "Wi-Fi");

    lv_obj_t *tv = lv_tabview_create(s.scr);
    lv_obj_set_width(tv, lv_pct(100));
    lv_obj_set_flex_grow(tv, 1);
    lv_obj_set_style_bg_color(tv, t->bg, 0);
    lv_obj_t *bar = lv_tabview_get_tab_bar(tv);
    lv_obj_set_style_bg_color(bar, t->bg, 0);
    lv_obj_set_style_text_font(bar, t->font_caption, 0);
    lv_tabview_set_tab_bar_size(tv, t->action_size / 3);
    join_tab_create(lv_tabview_add_tab(tv, "Join"));
    hotspot_tab_create(lv_tabview_add_tab(tv, "Hotspot"));
    /* Inactive tabs muted, the active one in the accent color. */
    for (int i = 0; i < 2; i++) {
        lv_obj_t *tb = lv_tabview_get_tab_button(tv, i);
        lv_obj_set_style_text_color(tb, t->off, 0);
        lv_obj_set_style_text_color(tb, t->primary, LV_STATE_CHECKED);
        lv_obj_set_style_bg_opa(tb, LV_OPA_TRANSP, LV_STATE_CHECKED);
        lv_obj_set_style_border_color(tb, t->primary, LV_STATE_CHECKED);
    }

    /* Toast: floating at the bottom, above everything else on this screen. */
    s.toast = lv_label_create(s.scr);
    lv_obj_add_flag(s.toast, LV_OBJ_FLAG_FLOATING | LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_width(s.toast, lv_pct(90));
    lv_label_set_long_mode(s.toast, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(s.toast, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s.toast, t->font_caption, 0);
    lv_obj_set_style_bg_color(s.toast, t->bg, 0);
    lv_obj_set_style_bg_opa(s.toast, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s.toast, t->primary, 0);
    lv_obj_set_style_border_width(s.toast, t->border_w, 0);
    lv_obj_set_style_radius(s.toast, t->pad, 0);
    lv_obj_set_style_pad_all(s.toast, t->pad, 0);
    lv_obj_align(s.toast, LV_ALIGN_BOTTOM_MID, 0, -t->pad * 2);

    screen_wifi_refresh();
    start_scan();
    ESP_LOGI(TAG, "opened");
    return s.scr;
}

void screen_wifi_refresh(void)
{
    if (!s.scr) {
        return;
    }
    wifi_mgr_status_t st;
    wifi_mgr_config_t cfg;
    wifi_manager_get_status(&st);
    wifi_manager_get_config(&cfg);
    bool saved = cfg.sta_ssid[0] != '\0';

    /* Join tab: what the station is doing. */
    if (st.mode == WIFI_MGR_MODE_STA && st.sta_connected) {
        lv_label_set_text_fmt(s.sta_status, LV_SYMBOL_OK " Connected to %s\nIP %s, %d dBm",
                              st.sta_ssid, st.sta_ip, st.sta_rssi);
    } else if (st.mode == WIFI_MGR_MODE_STA) {
        lv_label_set_text_fmt(s.sta_status, "Connecting to %s...", st.sta_ssid);
    } else if (st.sta_fallback) {
        lv_label_set_text_fmt(s.sta_status,
                              "Could not join %s, hotspot started instead.\n"
                              "Turn the hotspot off to retry.", cfg.sta_ssid);
    } else if (saved) {
        lv_label_set_text_fmt(s.sta_status, "Saved: %s (inactive, hotspot is on)", cfg.sta_ssid);
    } else {
        lv_label_set_text(s.sta_status, "No network saved. Tap one below to join.");
    }
    if (saved) {
        lv_obj_remove_state(s.forget_btn, LV_STATE_DISABLED);
    } else {
        lv_obj_add_state(s.forget_btn, LV_STATE_DISABLED);
    }

    /* Hotspot tab: the switch mirrors what is running (exclusive modes). */
    if (st.mode == WIFI_MGR_MODE_AP) {
        lv_obj_add_state(s.ap_switch, LV_STATE_CHECKED);
    } else {
        lv_obj_remove_state(s.ap_switch, LV_STATE_CHECKED);
    }
    if (st.ap_active) {
        lv_label_set_text_fmt(s.ap_info, "Name:  %s\nPassword:  %s\nAddress:  %s\nClients:  %u",
                              st.ap_ssid, st.ap_pass, st.ap_ip, (unsigned)st.ap_clients);
    } else {
        lv_label_set_text_fmt(s.ap_info, "Off\nName:  %s\nPassword:  %s", cfg.ap_ssid, cfg.ap_pass);
    }
    memset(&cfg, 0, sizeof(cfg));
}
