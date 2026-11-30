/**
 * @file ue_w_misc.c
 * @brief Misc widgets for the UI engine: line, keyboard, qrcode, barcode.
 */
#include <string.h>
#include "esp_log.h"
#include "ue_internal.h"

static const char *TAG = "ue_misc";

/* ---- line --------------------------------------------------------------- */

#if LV_USE_LINE
#define LINE_MAX_POINTS 256

static lv_obj_t *line_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_line_create(parent);
    lv_obj_set_style_line_width(o, 2, 0);
    lv_obj_set_style_line_rounded(o, true, 0);
    return o;
}

static bool point_of(const cJSON *p, lv_point_precise_t *out)
{
    const cJSON *x, *y;
    if (cJSON_IsArray(p) && cJSON_GetArraySize(p) == 2) {
        x = cJSON_GetArrayItem(p, 0);
        y = cJSON_GetArrayItem(p, 1);
    } else {
        x = ue_get(p, "x");
        y = ue_get(p, "y");
    }
    if (!cJSON_IsNumber(x) || !cJSON_IsNumber(y)) {
        return false;
    }
    out->x = (lv_value_precise_t)x->valuedouble;
    out->y = (lv_value_precise_t)y->valuedouble;
    return true;
}

static void line_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    bool b;
    if (ue_get_bool(node, "y_invert", &b, ctx)) {
        lv_line_set_y_invert(obj, b);
    }
    const cJSON *pts = ue_get(node, "points");
    if (!pts) {
        return;
    }
    int n = cJSON_IsArray(pts) ? cJSON_GetArraySize(pts) : -1;
    if (n < 0 || n > LINE_MAX_POINTS) {
        ue_warn(ctx, "'points' must be an array of up to %d [x, y] pairs", LINE_MAX_POINTS);
        return;
    }
    lv_point_precise_t *arr = n ? lv_malloc(sizeof(*arr) * (size_t)n) : NULL;
    if (n && !arr) {
        ue_warn(ctx, "'points': out of memory");
        return;
    }
    int cnt = 0;
    const cJSON *p;
    cJSON_ArrayForEach(p, pts) {
        if (point_of(p, &arr[cnt])) {
            cnt++;
        } else {
            ue_warn(ctx, "'points' items must be [x, y] or {x, y} (item skipped)");
        }
    }
    /* LVGL keeps the pointer: set the new array, then release the old one. */
    lv_line_set_points(obj, arr, (uint32_t)cnt);
    ue_own(obj, UE_OWN_WIDGET, arr, NULL);
}

static void line_describe(lv_obj_t *obj, cJSON *out)
{
    cJSON_AddNumberToObject(out, "point_count", lv_line_get_point_count(obj));
}

static const char *const LINE_PROPS[] = {"points", "y_invert", NULL};
#endif

/* ---- keyboard ----------------------------------------------------------- */

#if LV_USE_KEYBOARD && LV_USE_TEXTAREA
static const ue_enum_t KB_MODES[] = {
    {"text_lower", LV_KEYBOARD_MODE_TEXT_LOWER}, {"text_upper", LV_KEYBOARD_MODE_TEXT_UPPER},
    {"special", LV_KEYBOARD_MODE_SPECIAL}, {"number", LV_KEYBOARD_MODE_NUMBER}, {NULL, 0},
};

/* A keyboard keeps a raw pointer to its textarea. Each link registers a DELETE callback on
 * the textarea (user data = keyboard) so either side can be deleted first safely. */
static void kb_ta_deleted_cb(lv_event_t *e)
{
    lv_obj_t *kb = lv_event_get_user_data(e);
    ESP_LOGD(TAG, "linked textarea deleted; unlinking keyboard");
    lv_keyboard_set_textarea(kb, NULL);
}

static void kb_deleted_cb(lv_event_t *e)
{
    lv_obj_t *kb = lv_event_get_current_target(e);
    lv_obj_t *ta = lv_keyboard_get_textarea(kb);
    if (ta) {
        lv_obj_remove_event_cb_with_user_data(ta, kb_ta_deleted_cb, kb);
    }
}

static void kb_link(lv_obj_t *kb, lv_obj_t *ta)
{
    lv_obj_t *old = lv_keyboard_get_textarea(kb);
    if (old == ta) {
        return;
    }
    if (old) {
        lv_obj_remove_event_cb_with_user_data(old, kb_ta_deleted_cb, kb);
    }
    lv_keyboard_set_textarea(kb, ta);
    if (ta) {
        lv_obj_add_event_cb(ta, kb_ta_deleted_cb, LV_EVENT_DELETE, kb);
    }
}

static lv_obj_t *keyboard_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_keyboard_create(parent);
    lv_obj_add_event_cb(o, kb_deleted_cb, LV_EVENT_DELETE, NULL);
    return o;
}

static void keyboard_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *j;
    int e;
    bool b;
    if ((j = ue_get(node, "mode")) && ue_enum(j, KB_MODES, &e, ctx, "mode")) {
        lv_keyboard_set_mode(obj, (lv_keyboard_mode_t)e);
    }
    if (ue_get_bool(node, "popovers", &b, ctx)) {
        lv_keyboard_set_popovers(obj, b);
    }
    if ((j = ue_get(node, "textarea"))) {
        const char *id = cJSON_GetStringValue(j);
        if (cJSON_IsNull(j) || (id && !id[0])) {
            kb_link(obj, NULL);
        } else {
            lv_obj_t *ta = id ? ue_find(id) : NULL;
            if (!ta || !lv_obj_check_type(ta, &lv_textarea_class)) {
                ue_warn(ctx, "'textarea': no textarea with id '%s' (it must be created "
                             "before the keyboard)", id ? id : "?");
            } else {
                kb_link(obj, ta);
            }
        }
    }
}

static void keyboard_describe(lv_obj_t *obj, cJSON *out)
{
    int mode = lv_keyboard_get_mode(obj);
    for (const ue_enum_t *m = KB_MODES; m->name; m++) {
        if (m->value == mode) {
            cJSON_AddStringToObject(out, "mode", m->name);
        }
    }
    ue_meta_t *m = ue_meta(lv_keyboard_get_textarea(obj));
    if (m && m->id[0]) {
        cJSON_AddStringToObject(out, "textarea", m->id);
    }
}

static const char *const KEYBOARD_PROPS[] = {"textarea", "mode", "popovers", NULL};
#endif

/* ---- qrcode / barcode --------------------------------------------------- */

#if LV_USE_QRCODE || LV_USE_BARCODE
/** Reads "data" into an owned copy; returns the data to (re)encode, or NULL. */
static const char *code_data(lv_obj_t *obj, const cJSON *node, bool restyled, ue_ctx_t *ctx)
{
    const char *s = ue_get_str(node, "data", ctx);
    if (s) {
        char *copy = lv_strdup(s);
        ue_own(obj, UE_OWN_WIDGET, copy, NULL);
        return copy;
    }
    /* Size/colors changed: re-encode the stored data. */
    ue_meta_t *m = ue_meta(obj);
    return (restyled && m) ? m->owned[UE_OWN_WIDGET].p : NULL;
}

static void code_describe(lv_obj_t *obj, cJSON *out)
{
    ue_meta_t *m = ue_meta(obj);
    if (m && m->owned[UE_OWN_WIDGET].p) {
        cJSON_AddStringToObject(out, "data", m->owned[UE_OWN_WIDGET].p);
    }
}
#endif

#if LV_USE_QRCODE
static lv_obj_t *qrcode_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_qrcode_create(parent);
    lv_qrcode_set_size(o, 150);
    lv_qrcode_set_dark_color(o, lv_color_black());
    lv_qrcode_set_light_color(o, lv_color_white());
    return o;
}

static void qrcode_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    bool restyled = false, b;
    int32_t v;
    lv_color_t c;
    if (ue_get_int(node, "size", &v, ctx)) {
        if (v < 20 || v > 480) {
            ue_warn(ctx, "'size' must be 20..480");
        } else {
            lv_qrcode_set_size(obj, v);
            restyled = true;
        }
    }
    if (ue_get(node, "dark_color")) {
        if (ue_parse_color(ue_get(node, "dark_color"), &c)) {
            lv_qrcode_set_dark_color(obj, c);
            restyled = true;
        } else {
            ue_warn(ctx, "'dark_color': invalid color");
        }
    }
    if (ue_get(node, "light_color")) {
        if (ue_parse_color(ue_get(node, "light_color"), &c)) {
            lv_qrcode_set_light_color(obj, c);
            restyled = true;
        } else {
            ue_warn(ctx, "'light_color': invalid color");
        }
    }
    if (ue_get_bool(node, "quiet_zone", &b, ctx)) {
        lv_qrcode_set_quiet_zone(obj, b);
        restyled = true;
    }
    const char *data = code_data(obj, node, restyled, ctx);
    if (data && lv_qrcode_update(obj, data, strlen(data)) != LV_RESULT_OK) {
        ue_warn(ctx, "'data' could not be encoded (too long for the QR code?)");
    }
}

static const char *const QRCODE_PROPS[] = {"data", "size", "dark_color", "light_color",
                                           "quiet_zone", NULL};
#endif

#if LV_USE_BARCODE
static const ue_enum_t BC_ENC[] = {
    {"code128_gs1", LV_BARCODE_ENCODING_CODE128_GS1},
    {"code128_raw", LV_BARCODE_ENCODING_CODE128_RAW}, {NULL, 0},
};
static const ue_enum_t BC_DIR[] = {
    {"horizontal", LV_DIR_HOR}, {"vertical", LV_DIR_VER}, {NULL, 0},
};

static lv_obj_t *barcode_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_barcode_create(parent);
    lv_obj_set_height(o, 60);
    lv_barcode_set_tiled(o, true);  /* 1 px high buffer repeated: independent of the height */
    lv_barcode_set_dark_color(o, lv_color_black());
    lv_barcode_set_light_color(o, lv_color_white());
    return o;
}

static void barcode_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    bool restyled = false, b;
    int32_t v;
    int e;
    lv_color_t c;
    const cJSON *j;
    if (ue_get_int(node, "scale", &v, ctx)) {
        lv_barcode_set_scale(obj, (uint16_t)(v < 1 ? 1 : v > 10 ? 10 : v));
        restyled = true;
    }
    if ((j = ue_get(node, "dark_color"))) {
        if (ue_parse_color(j, &c)) {
            lv_barcode_set_dark_color(obj, c);
            restyled = true;
        } else {
            ue_warn(ctx, "'dark_color': invalid color");
        }
    }
    if ((j = ue_get(node, "light_color"))) {
        if (ue_parse_color(j, &c)) {
            lv_barcode_set_light_color(obj, c);
            restyled = true;
        } else {
            ue_warn(ctx, "'light_color': invalid color");
        }
    }
    if ((j = ue_get(node, "direction")) && ue_enum(j, BC_DIR, &e, ctx, "direction")) {
        lv_barcode_set_direction(obj, (lv_dir_t)e);
        restyled = true;
    }
    if (ue_get_bool(node, "tiled", &b, ctx)) {
        lv_barcode_set_tiled(obj, b);
        restyled = true;
    }
    if ((j = ue_get(node, "encoding")) && ue_enum(j, BC_ENC, &e, ctx, "encoding")) {
        lv_barcode_set_encoding(obj, (lv_barcode_encoding_t)e);
        restyled = true;
    }
    const char *data = code_data(obj, node, restyled, ctx);
    if (data && lv_barcode_update(obj, data) != LV_RESULT_OK) {
        ue_warn(ctx, "'data' could not be encoded as Code 128");
    }
}

static const char *const BARCODE_PROPS[] = {"data", "scale", "dark_color", "light_color",
                                            "direction", "tiled", "encoding", NULL};
#endif

/* ---- Registry ----------------------------------------------------------- */

static const ue_widget_t WIDGETS[] = {
#if LV_USE_LINE
    {.type = "line",
     .desc = "Polyline: points [[x,y], ...] (px, relative to the widget), y_invert. Style "
             "with line_color, line_width, line_rounded, line_dash_width/gap.",
     .create = line_create, .apply = line_apply, .describe = line_describe,
     .props = LINE_PROPS},
#endif
#if LV_USE_KEYBOARD && LV_USE_TEXTAREA
    {.type = "keyboard",
     .desc = "On-screen keyboard typing into a textarea: textarea (id of a textarea created "
             "earlier; null unlinks), mode text_lower|text_upper|special|number, popovers. "
             "Defaults to full width, half height, bottom aligned.",
     .create = keyboard_create, .apply = keyboard_apply, .describe = keyboard_describe,
     .props = KEYBOARD_PROPS, .no_children = true},
#endif
#if LV_USE_QRCODE
    {.type = "qrcode",
     .desc = "QR code: data (text/URL), size (px, square, default 150), dark_color, "
             "light_color, quiet_zone.",
     .create = qrcode_create, .apply = qrcode_apply, .describe = code_describe,
     .props = QRCODE_PROPS, .no_children = true},
#endif
#if LV_USE_BARCODE
    {.type = "barcode",
     .desc = "Code 128 barcode: data, scale (1-10 px per module), h (bar height, default "
             "60), dark_color, light_color, direction horizontal|vertical, tiled (default true), "
             "encoding "
             "code128_gs1|code128_raw.",
     .create = barcode_create, .apply = barcode_apply, .describe = code_describe,
     .props = BARCODE_PROPS, .no_children = true},
#endif
};

size_t ue_widgets_misc(const ue_widget_t **out)
{
    *out = WIDGETS;
    return sizeof(WIDGETS) / sizeof(WIDGETS[0]);
}
