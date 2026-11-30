/**
 * @file ui.c
 * @brief Public UI entry points (ui.h): initialization, locking, and dispatch.
 *
 * This is the only compilation unit that takes the display lock. The feature
 * units (theme, toolbar, buttons, screens) assume the lock is already held,
 * which keeps them simple and lets them call each other freely.
 */
#include "ui.h"

#include "board_api.h"
#include "esp_log.h"
#include "screen_home.h"
#include "ui_internal.h"
#include "ui_theme.h"
#include "ui_toolbar.h"

static ui_action_cb_t s_cb;   /**< Application action handler (may be NULL). */
static void *s_user_ctx;      /**< Forwarded to s_cb. */
static bool s_ready;          /**< Set once all widgets exist; setters are no-ops before that. */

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
    if (s_cb) {
        s_cb(action, s_user_ctx);
    }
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
    ui_theme_init();
    ui_toolbar_create();
    lv_screen_load(screen_home_create());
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
        board_display_unlock();
    }
}

void ui_set_ap(bool active, const char *ssid, const char *ip, const char *mac)
{
    ESP_LOGD(TAG, "ap: %s ssid='%s' ip=%s mac=%s", active ? "on" : "off", ssid ? ssid : "",
             ip ? ip : "", mac ? mac : "");
    if (s_ready && board_display_lock(BOARD_LOCK_FOREVER)) {
        ui_toolbar_set_ap(active, ssid, ip, mac);
        board_display_unlock();
    }
}

void ui_set_mcp_running(bool running)
{
    ESP_LOGI(TAG, "MCP %s", running ? "running" : "stopped");
    if (s_ready && board_display_lock(BOARD_LOCK_FOREVER)) {
        screen_home_set_mcp_running(running);
        board_display_unlock();
    }
}
