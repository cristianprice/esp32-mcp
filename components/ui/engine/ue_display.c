#include <string.h>
#include "board_api.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "ue_gfx.h"
#include "ui_internal.h"
#include "ui_theme.h"

static const char *TAG = "ui_display";

static esp_err_t save_settings(void)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open("display", NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    uint32_t settings = (uint32_t)lv_display_get_rotation(NULL) |
                        ((uint32_t)board_backlight_get() << 8);
    err = nvs_set_u32(handle, "settings", settings);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

void ui_display_restore(void)
{
    /* Wi-Fi uses the same default partition later; never erase it here. */
    esp_err_t err = nvs_flash_init();
    uint32_t settings = 100u << 8;
    if (err == ESP_OK) {
        nvs_handle_t handle;
        if (nvs_open("display", NVS_READONLY, &handle) == ESP_OK) {
            uint32_t stored;
            if (nvs_get_u32(handle, "settings", &stored) == ESP_OK &&
                !(stored & ~0x0000ff03u) && (stored >> 8) <= 100) {
                settings = stored;
            }
            nvs_close(handle);
        }
    } else {
        ESP_LOGW(TAG, "display settings unavailable: %s", esp_err_to_name(err));
    }
    err = board_display_set_rotation((settings & 3) * 90);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "restoring rotation failed: %s", esp_err_to_name(err));
    }
    board_backlight_set(settings >> 8);
}

cJSON *ui_engine_display_set(const cJSON *args, ui_engine_report_t *rep)
{
    ue_ctx_t ctx = {.rep = rep};
    int32_t rotation = -1, brightness = -1;
    bool persist = true;
    const cJSON *r = ue_get(args, "rotation");
    const cJSON *p = ue_get(args, "persist");
    const cJSON *o = ue_get(args, "orientation");
    rotation = ue_gfx_int(args, "rotation", -1, 0, 270, &ctx);
    brightness = ue_gfx_int(args, "brightness", -1, 0, 100, &ctx);
    if (r && rotation % 90) {
        ue_fail(&ctx, "'rotation' must be 0, 90, 180 or 270");
    }
    if (p && !ue_get_bool(args, "persist", &persist, &ctx)) {
        ue_fail(&ctx, "'persist' must be true or false");
    }
    if (o) {
        const char *orientation = cJSON_GetStringValue(o);
        if (r || !orientation ||
            (strcmp(orientation, "portrait") && strcmp(orientation, "landscape"))) {
            ue_fail(&ctx, "use either 'rotation' or 'orientation': portrait|landscape");
        } else {
            const board_caps_t *caps = board_get_caps();
            bool native_landscape = caps->width > caps->height;
            rotation = (native_landscape == !strcmp(orientation, "landscape")) ? 0 : 90;
        }
    }
    if (ctx.failed || !ui_lock()) {
        if (!ctx.failed) {
            ue_fail(&ctx, "display busy");
        }
        return NULL;
    }
    esp_err_t err = ESP_OK;
    if (brightness >= 0) {
        err = board_backlight_set(brightness);
    }
    int old_rotation = (int)lv_display_get_rotation(NULL) * 90;
    if (err == ESP_OK && rotation >= 0 && rotation != old_rotation) {
        err = board_display_set_rotation(rotation);
        if (err == ESP_OK) {
            ui_theme_init();
            ue_relayout(&ctx);
            ue_events_rotation();
        }
    }
    cJSON *out = NULL;
    if (err != ESP_OK) {
        ue_fail(&ctx, "display update failed: %s", esp_err_to_name(err));
    } else {
        bool saved = false;
        if (persist) {
            err = save_settings();
            saved = err == ESP_OK;
            if (!saved) {
                ue_warn(&ctx, "display changed but could not persist settings: %s",
                        esp_err_to_name(err));
            }
        }
        out = ui_engine_display_info();
        cJSON_AddBoolToObject(out, "persisted", saved);
    }
    ui_unlock();
    return out;
}

static void issue(cJSON *issues, const char *type, lv_obj_t *obj, lv_obj_t *other)
{
    if (cJSON_GetArraySize(issues) >= 64) {
        return;
    }
    cJSON *item = cJSON_CreateObject();
    cJSON_AddStringToObject(item, "type", type);
    ue_meta_t *meta = ue_meta(obj);
    cJSON_AddStringToObject(item, "id", meta && *meta->id ? meta->id : "(anonymous)");
    if (other) {
        meta = ue_meta(other);
        cJSON_AddStringToObject(item, "other", meta && *meta->id ? meta->id : "(anonymous)");
    }
    cJSON_AddItemToArray(issues, item);
}

static void inspect_layout(lv_obj_t *parent, cJSON *issues)
{
    lv_area_t bounds;
    lv_obj_get_content_coords(parent, &bounds);
    uint32_t count = lv_obj_get_child_count(parent);
    for (uint32_t i = 0; i < count && cJSON_GetArraySize(issues) < 64; i++) {
        lv_obj_t *obj = lv_obj_get_child(parent, i);
        if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) {
            continue;
        }
        if (ue_meta(obj)) {
            lv_area_t area;
            lv_obj_get_coords(obj, &area);
            if (area.x1 < bounds.x1 || area.y1 < bounds.y1 ||
                area.x2 > bounds.x2 || area.y2 > bounds.y2) {
                issue(issues, "overflow", obj, NULL);
            }
            for (uint32_t j = 0; j < i; j++) {
                lv_obj_t *other = lv_obj_get_child(parent, j);
                if (!ue_meta(other) || lv_obj_has_flag(other, LV_OBJ_FLAG_HIDDEN)) {
                    continue;
                }
                lv_area_t other_area;
                lv_obj_get_coords(other, &other_area);
                if (area.x1 <= other_area.x2 && other_area.x1 <= area.x2 &&
                    area.y1 <= other_area.y2 && other_area.y1 <= area.y2) {
                    issue(issues, "overlap", obj, other);
                }
            }
            if (lv_obj_check_type(obj, &lv_label_class)) {
                lv_point_t text;
                lv_label_long_mode_t mode = lv_label_get_long_mode(obj);
                lv_text_get_size(&text, lv_label_get_text(obj),
                                 lv_obj_get_style_text_font(obj, LV_PART_MAIN),
                                 lv_obj_get_style_text_letter_space(obj, LV_PART_MAIN),
                                 lv_obj_get_style_text_line_space(obj, LV_PART_MAIN),
                                 mode == LV_LABEL_LONG_MODE_WRAP ?
                                 LV_MAX(1, lv_obj_get_content_width(obj)) : LV_COORD_MAX,
                                 LV_TEXT_FLAG_NONE);
                if (text.x > lv_obj_get_content_width(obj) ||
                    text.y > lv_obj_get_content_height(obj)) {
                    issue(issues, "text_clipped", obj, NULL);
                }
            }
        }
        inspect_layout(obj, issues);
    }
}

cJSON *ui_engine_layout_report(ui_engine_report_t *rep)
{
    ue_ctx_t ctx = {.rep = rep};
    if (!ue_begin(&ctx, false)) {
        return NULL;
    }
    cJSON *out = cJSON_CreateObject();
    cJSON *issues = cJSON_AddArrayToObject(out, "issues");
    inspect_layout(ue_find("root"), issues);
    cJSON_AddBoolToObject(out, "truncated", cJSON_GetArraySize(issues) >= 64);
    cJSON_AddItemToObject(out, "display", ui_engine_display_info());
    ue_end();
    return out;
}
