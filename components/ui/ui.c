/**
 * @file ui.c
 * @brief Public UI entry points (ui.h): initialization, locking, and dispatch.
 *
 * The feature units (theme, toolbar, buttons, screens) assume the lock is
 * already held, which keeps them simple and lets them call each other freely.
 * Code paths that start outside LVGL (status setters here, Wi-Fi scan results
 * in screen_wifi.c) take it through ui_lock()/ui_unlock().
 *
 * Navigation: the home screen lives for the whole run; other screens are
 * created when opened and deleted when the user goes back.
 */
#include "ui.h"

#include "board_api.h"
#include "esp_log.h"
#include "screen_home.h"
#include "screen_wifi.h"
#include "ui_internal.h"
#include "ui_theme.h"
#include "ui_toolbar.h"

static ui_action_cb_t s_cb;   /**< Application action handler (may be NULL). */
static void *s_user_ctx;      /**< Forwarded to s_cb. */
static bool s_ready;          /**< Set once all widgets exist; setters are no-ops before that. */
static lv_obj_t *s_home;      /**< Home screen, kept alive while other screens are shown. */

#define SCREEN_ANIM_MS 200     /**< Slide duration when switching screens. */

static const char *TAG = "ui";

/** Name of an action for log output. */
static const char *action_name(ui_action_t a)
{
    switch (a) {
    case UI_ACTION_WIFI_CONFIG:
        return "WIFI_CONFIG";
    case UI_ACTION_MCP_TOGGLE:
        return "MCP_TOGGLE";
    }
    return "?";
}

void ui_emit_action(ui_action_t action)
{
    ESP_LOGI(TAG, "action %s", action_name(action));
    /* Navigation is handled here; the application is still notified. */
    if (action == UI_ACTION_WIFI_CONFIG) {
        ui_show_wifi();
    }
    if (s_cb) {
        s_cb(action, s_user_ctx);
    }
}

bool ui_lock(void)
{
    if (!board_display_lock(BOARD_LOCK_FOREVER)) {
        ESP_LOGW(TAG, "display lock unavailable");
        return false;
    }
    return true;
}

void ui_unlock(void)
{
    board_display_unlock();
}

void ui_show_wifi(void)
{
    /* Double taps during the slide-in must not create a second instance. */
    if (screen_wifi_is_open()) {
        ESP_LOGD(TAG, "Wi-Fi screen already open");
        return;
    }
    lv_screen_load_anim(screen_wifi_create(), LV_SCREEN_LOAD_ANIM_MOVE_LEFT, SCREEN_ANIM_MS, 0, false);
}

lv_obj_t *ui_home_screen(void)
{
    return s_home;
}

void ui_show_home(void)
{
    /* auto_del: the screen being left is deleted once the slide finishes. */
    lv_screen_load_anim(s_home, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT, SCREEN_ANIM_MS, 0, true);
}

esp_err_t ui_init(ui_action_cb_t cb, void *user_ctx)
{
    s_cb = cb;
    s_user_ctx = user_ctx;

    if (!board_display_lock(BOARD_LOCK_FOREVER)) {
        ESP_LOGE(TAG, "init: display lock unavailable");
        return ESP_ERR_TIMEOUT;
    }
    /* Order matters: the theme sizes everything, and screens need the toolbar height. */
    ui_display_restore();
    ui_theme_init();
    ui_toolbar_create();
    s_home = screen_home_create();
    lv_screen_load(s_home);
    s_ready = true;
    board_display_unlock();
    ESP_LOGI(TAG, "ready: toolbar %ld px, home screen loaded", (long)ui_toolbar_height());
    return ESP_OK;
}

/*
 * Status setters: called from Wi-Fi / MCP tasks, so each one takes the
 * (recursive) display lock around the widget update.
 */

void ui_set_sta(bool connected, const char *ssid, const char *ip, const char *mac)
{
    ESP_LOGD(TAG, "sta: %s ssid='%s' ip=%s mac=%s", connected ? "up" : "down", ssid ? ssid : "",
             ip ? ip : "", mac ? mac : "");
    if (s_ready && board_display_lock(BOARD_LOCK_FOREVER)) {
        ui_toolbar_set_sta(connected, ssid, ip, mac);
        screen_wifi_refresh();
        board_display_unlock();
    }
}

void ui_set_ap(bool active, const char *ssid, const char *ip, const char *mac)
{
    ESP_LOGD(TAG, "ap: %s ssid='%s' ip=%s mac=%s", active ? "on" : "off", ssid ? ssid : "",
             ip ? ip : "", mac ? mac : "");
    if (s_ready && board_display_lock(BOARD_LOCK_FOREVER)) {
        ui_toolbar_set_ap(active, ssid, ip, mac);
        screen_wifi_refresh();
        board_display_unlock();
    }
}

void ui_set_mcp_running(bool running, const char *url)
{
    ESP_LOGI(TAG, "MCP %s %s", running ? "running" : "stopped", url ? url : "");
    if (s_ready && board_display_lock(BOARD_LOCK_FOREVER)) {
        screen_home_set_mcp_running(running, url);
        board_display_unlock();
    }
}
