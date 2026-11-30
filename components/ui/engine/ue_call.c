/**
 * @file ue_call.c
 * @brief ui_widget_call (common + per-widget methods) and ui_animate for the UI engine.
 */
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "ue_internal.h"
#include "ui_internal.h"

static const char *TAG = "ue_call";

/* ---- Methods ------------------------------------------------------------ */

const char *const UE_COMMON_METHODS[] = {
    "scroll_to(x=0, y=0, anim=false) - scroll the widget's content to a position",
    "scroll_by(dx=0, dy=0, anim=false)",
    "scroll_to_view(anim=false) - scroll all parents so the widget is visible",
    "get_scroll() - returns x, y, top, bottom, left, right (remaining scroll in px)",
    "move_foreground()", "move_background()",
    NULL,
};

static bool common_call(lv_obj_t *obj, const char *method, const cJSON *args, cJSON *out,
                        ue_ctx_t *ctx)
{
    int32_t x = 0, y = 0;
    lv_anim_enable_t anim = ue_get_anim(args, ctx);
    if (strcmp(method, "scroll_to") == 0) {
        ue_get_int(args, "x", &x, ctx);
        ue_get_int(args, "y", &y, ctx);
        lv_obj_scroll_to(obj, x, y, anim);
    } else if (strcmp(method, "scroll_by") == 0) {
        ue_get_int(args, "dx", &x, ctx);
        ue_get_int(args, "dy", &y, ctx);
        /* LVGL scrolls content by +d = content moves right/down; invert for intuition. */
        lv_obj_scroll_by(obj, -x, -y, anim);
    } else if (strcmp(method, "scroll_to_view") == 0) {
        lv_obj_scroll_to_view_recursive(obj, anim);
    } else if (strcmp(method, "get_scroll") == 0) {
        cJSON_AddNumberToObject(out, "x", lv_obj_get_scroll_x(obj));
        cJSON_AddNumberToObject(out, "y", lv_obj_get_scroll_y(obj));
        cJSON_AddNumberToObject(out, "top", lv_obj_get_scroll_top(obj));
        cJSON_AddNumberToObject(out, "bottom", lv_obj_get_scroll_bottom(obj));
        cJSON_AddNumberToObject(out, "left", lv_obj_get_scroll_left(obj));
        cJSON_AddNumberToObject(out, "right", lv_obj_get_scroll_right(obj));
    } else if (strcmp(method, "move_foreground") == 0) {
        lv_obj_move_foreground(obj);
    } else if (strcmp(method, "move_background") == 0) {
        lv_obj_move_background(obj);
    } else {
        return false;
    }
    return true;
}

/** Comma-separated method names (without signatures) for error messages. */
static void method_names(const char *const *list, char *buf, size_t len, size_t *pos)
{
    for (; list && *list && *pos < len; list++) {
        size_t n = strcspn(*list, "(");
        *pos += snprintf(buf + *pos, len - *pos, "%s%.*s", *pos ? ", " : "", (int)n, *list);
    }
}

cJSON *ui_engine_call(const char *id, const char *method, const cJSON *args,
                      ui_engine_report_t *rep)
{
    rep->error[0] = '\0';
    rep->created = 0;
    ue_ctx_t ctx = {.rep = rep};
    snprintf(ctx.path, sizeof(ctx.path), "%s.%s", id ? id : "", method ? method : "");
    if (!method || !method[0]) {
        ue_fail(&ctx, "'method' is required");
        return NULL;
    }
    if (args && !cJSON_IsObject(args)) {
        ue_fail(&ctx, "'args' must be an object");
        return NULL;
    }
    if (!ui_lock()) {
        snprintf(rep->error, sizeof(rep->error), "display busy");
        return NULL;
    }
    cJSON *out = cJSON_CreateObject();
    lv_obj_t *obj = ue_find(id);
    const ue_widget_t *w = ue_type_of(obj);
    if (!obj) {
        ue_fail(&ctx, "no widget with id '%s' (see ui_get_tree)", id ? id : "");
    } else {
        bool done = (w && w->call && w->call(obj, method, args, out, &ctx)) ||
                    common_call(obj, method, args, out, &ctx);
        if (!done) {
            char names[300];
            size_t pos = 0;
            names[0] = '\0';
            method_names(w ? w->methods : NULL, names, sizeof(names), &pos);
            method_names(UE_COMMON_METHODS, names, sizeof(names), &pos);
            ue_fail(&ctx, "%s has no method '%s'. Available: %s", w ? w->type : "root", method,
                    names);
        }
    }
    ui_unlock();
    if (ctx.failed) {
        cJSON_Delete(out);
        return NULL;
    }
    ESP_LOGI(TAG, "call %s.%s ok", id ? id : "root", method);
    return out;
}

/* ---- Animations --------------------------------------------------------- */

static int32_t value_get(lv_obj_t *o)
{
#if LV_USE_SLIDER
    if (lv_obj_check_type(o, &lv_slider_class)) {
        return lv_slider_get_value(o);
    }
#endif
#if LV_USE_BAR
    if (lv_obj_check_type(o, &lv_bar_class)) {
        return lv_bar_get_value(o);
    }
#endif
#if LV_USE_ARC
    if (lv_obj_check_type(o, &lv_arc_class)) {
        return lv_arc_get_value(o);
    }
#endif
#if LV_USE_SPINBOX
    if (lv_obj_check_type(o, &lv_spinbox_class)) {
        return lv_spinbox_get_value(o);
    }
#endif
    return 0;
}

static bool has_value(lv_obj_t *o)
{
    (void)o;
    return
#if LV_USE_SLIDER
        lv_obj_check_type(o, &lv_slider_class) ||
#endif
#if LV_USE_BAR
        lv_obj_check_type(o, &lv_bar_class) ||
#endif
#if LV_USE_ARC
        lv_obj_check_type(o, &lv_arc_class) ||
#endif
#if LV_USE_SPINBOX
        lv_obj_check_type(o, &lv_spinbox_class) ||
#endif
        false;
}

static void value_exec(void *var, int32_t v)
{
    lv_obj_t *o = var;
#if LV_USE_SLIDER
    if (lv_obj_check_type(o, &lv_slider_class)) {
        lv_slider_set_value(o, v, LV_ANIM_OFF);
        return;
    }
#endif
#if LV_USE_BAR
    if (lv_obj_check_type(o, &lv_bar_class)) {
        lv_bar_set_value(o, v, LV_ANIM_OFF);
        return;
    }
#endif
#if LV_USE_ARC
    if (lv_obj_check_type(o, &lv_arc_class)) {
        lv_arc_set_value(o, v);
        return;
    }
#endif
#if LV_USE_SPINBOX
    if (lv_obj_check_type(o, &lv_spinbox_class)) {
        lv_spinbox_set_value(o, v);
        return;
    }
#endif
}

static void x_exec(void *o, int32_t v) { lv_obj_set_x(o, v); }
static void y_exec(void *o, int32_t v) { lv_obj_set_y(o, v); }
static void w_exec(void *o, int32_t v) { lv_obj_set_width(o, v); }
static void h_exec(void *o, int32_t v) { lv_obj_set_height(o, v); }
static void opa_exec(void *o, int32_t v) { lv_obj_set_style_opa(o, (lv_opa_t)v, 0); }
static void angle_exec(void *o, int32_t v) { lv_obj_set_style_transform_rotation(o, v, 0); }
static void zoom_exec(void *o, int32_t v)
{
    lv_obj_set_style_transform_scale(o, v * 256 / 100, 0);
}
static void tx_exec(void *o, int32_t v) { lv_obj_set_style_translate_x(o, v, 0); }
static void ty_exec(void *o, int32_t v) { lv_obj_set_style_translate_y(o, v, 0); }

static int32_t x_get(lv_obj_t *o) { return lv_obj_get_x(o); }
static int32_t y_get(lv_obj_t *o) { return lv_obj_get_y(o); }
static int32_t w_get(lv_obj_t *o) { return lv_obj_get_width(o); }
static int32_t h_get(lv_obj_t *o) { return lv_obj_get_height(o); }
static int32_t opa_get(lv_obj_t *o) { return lv_obj_get_style_opa(o, 0); }
static int32_t angle_get(lv_obj_t *o) { return lv_obj_get_style_transform_rotation(o, 0); }
static int32_t zoom_get(lv_obj_t *o)
{
    return lv_obj_get_style_transform_scale_x(o, 0) * 100 / 256;
}
static int32_t tx_get(lv_obj_t *o) { return lv_obj_get_style_translate_x(o, 0); }
static int32_t ty_get(lv_obj_t *o) { return lv_obj_get_style_translate_y(o, 0); }

typedef struct {
    const char *name;
    lv_anim_exec_xcb_t exec;
    int32_t (*get)(lv_obj_t *o);
    int32_t mul;  /**< User units -> exec units (angle: degrees -> 0.1 degrees). */
    bool pivot;   /**< Transform: rotate/zoom around the center. */
} anim_prop_t;

static const anim_prop_t PROPS[] = {
    {"x", x_exec, x_get, 1, false},
    {"y", y_exec, y_get, 1, false},
    {"w", w_exec, w_get, 1, false},
    {"h", h_exec, h_get, 1, false},
    {"opa", opa_exec, opa_get, 1, false},
    {"angle", angle_exec, angle_get, 10, true},
    {"zoom", zoom_exec, zoom_get, 1, true},
    {"translate_x", tx_exec, tx_get, 1, false},
    {"translate_y", ty_exec, ty_get, 1, false},
    {"value", value_exec, value_get, 1, false},
};
#define PROP_COUNT (sizeof(PROPS) / sizeof(PROPS[0]))

const char *const UE_ANIM_PROPS[] = {
    "x", "y", "w", "h (px)", "opa (0-255)", "angle (degrees, around the center)",
    "zoom (percent, 100 = normal)", "translate_x", "translate_y",
    "value (bar, slider, arc, spinbox)", NULL,
};

static const ue_enum_t PATHS[] = {
    {"linear", 0}, {"ease_in", 1}, {"ease_out", 2}, {"ease_in_out", 3},
    {"overshoot", 4}, {"bounce", 5}, {"step", 6}, {NULL, 0},
};
static const lv_anim_path_cb_t PATH_CBS[] = {
    lv_anim_path_linear, lv_anim_path_ease_in, lv_anim_path_ease_out,
    lv_anim_path_ease_in_out, lv_anim_path_overshoot, lv_anim_path_bounce,
    lv_anim_path_step,
};

static void anim_start(lv_obj_t *obj, const anim_prop_t *p, const cJSON *spec, cJSON *out,
                       ue_ctx_t *ctx)
{
    int32_t from, to, dur = 500, delay = 0, rdelay = 0;
    if (!ue_get_int(spec, "to", &to, ctx)) {
        ue_fail(ctx, "'to' (number) is required");
        return;
    }
    if (ue_get_int(spec, "from", &from, ctx)) {
        from *= p->mul;
    } else {
        lv_obj_update_layout(obj);
        from = p->get(obj);
    }
    to *= p->mul;
    ue_get_int(spec, "duration", &dur, ctx);
    ue_get_int(spec, "delay", &delay, ctx);
    ue_get_int(spec, "repeat_delay", &rdelay, ctx);
    dur = dur < 0 ? 0 : dur > 60000 ? 60000 : dur;
    int path = 3;
    const cJSON *j = ue_get(spec, "path");
    if (j) {
        ue_enum(j, PATHS, &path, ctx, "path");
    }
    uint32_t repeat = 0;
    j = ue_get(spec, "repeat");
    if (cJSON_IsNumber(j)) {
        repeat = j->valueint < 0 ? 0 : (uint32_t)j->valueint;
    } else if (cJSON_IsString(j) && strcmp(j->valuestring, "infinite") == 0) {
        repeat = LV_ANIM_REPEAT_INFINITE;
    } else if (j) {
        ue_warn(ctx, "'repeat' must be a count or \"infinite\"");
    }
    bool playback = false;
    ue_get_bool(spec, "playback", &playback, ctx);

    if (p->exec == opa_exec) {
        from = LV_CLAMP(0, from, 255);
        to = LV_CLAMP(0, to, 255);
    }
    if ((p->exec == x_exec || p->exec == y_exec) && lv_obj_get_parent(obj) &&
        lv_obj_get_style_layout(lv_obj_get_parent(obj), 0) != LV_LAYOUT_NONE &&
        !lv_obj_has_flag(obj, LV_OBJ_FLAG_IGNORE_LAYOUT) &&
        !lv_obj_has_flag(obj, LV_OBJ_FLAG_FLOATING)) {
        ue_warn(ctx, "the parent's layout positions this widget; animate translate_x/"
                     "translate_y instead of x/y");
    }
    if (p->pivot) {
        lv_obj_set_style_transform_pivot_x(obj, lv_pct(50), 0);
        lv_obj_set_style_transform_pivot_y(obj, lv_pct(50), 0);
    }

    lv_anim_delete(obj, p->exec);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, p->exec);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, (uint32_t)dur);
    lv_anim_set_delay(&a, (uint32_t)(delay < 0 ? 0 : delay));
    lv_anim_set_path_cb(&a, PATH_CBS[path]);
    lv_anim_set_repeat_count(&a, repeat);
    lv_anim_set_repeat_delay(&a, (uint32_t)(rdelay < 0 ? 0 : rdelay));
    if (playback) {
        lv_anim_set_reverse_duration(&a, (uint32_t)dur);
    }
    if (!lv_anim_start(&a)) {
        ue_fail(ctx, "out of memory");
        return;
    }
    cJSON_AddStringToObject(out, "prop", p->name);
    cJSON_AddNumberToObject(out, "from", from / p->mul);
    cJSON_AddNumberToObject(out, "to", to / p->mul);
    cJSON_AddNumberToObject(out, "duration", dur);
    ESP_LOGI(TAG, "animate %s %ld -> %ld, %ld ms, repeat %lu%s", p->name, (long)from,
             (long)to, (long)dur, (unsigned long)repeat, playback ? ", playback" : "");
}

cJSON *ui_engine_animate(const cJSON *spec, ui_engine_report_t *rep)
{
    rep->error[0] = '\0';
    rep->created = 0;
    ue_ctx_t ctx = {.rep = rep};
    const char *id = cJSON_GetStringValue(ue_get(spec, "id"));
    const char *prop = cJSON_GetStringValue(ue_get(spec, "prop"));
    bool stop = cJSON_IsTrue(ue_get(spec, "stop"));
    snprintf(ctx.path, sizeof(ctx.path), "%s%s%s", id ? id : "", prop ? "." : "",
             prop ? prop : "");
    if (!id) {
        ue_fail(&ctx, "'id' is required");
        return NULL;
    }
    const anim_prop_t *p = NULL;
    for (size_t i = 0; prop && i < PROP_COUNT; i++) {
        if (strcmp(PROPS[i].name, prop) == 0) {
            p = &PROPS[i];
        }
    }
    if (!p && (prop || !stop)) {
        ue_fail(&ctx, "'prop' must be one of: x, y, w, h, opa, angle, zoom, translate_x, "
                      "translate_y, value");
        return NULL;
    }
    if (!ui_lock()) {
        snprintf(rep->error, sizeof(rep->error), "display busy");
        return NULL;
    }
    cJSON *out = cJSON_CreateObject();
    lv_obj_t *obj = ue_find(id);
    if (!obj || !ue_meta(obj)) {
        ue_fail(&ctx, "no widget with id '%s' (see ui_get_tree)", id);
    } else if (stop) {
        /* lv_anim_delete(obj, NULL) would also stop LVGL's own (scroll, value) animations. */
        int n = 0;
        for (size_t i = 0; i < PROP_COUNT; i++) {
            if (!p || p == &PROPS[i]) {
                n += lv_anim_delete(obj, PROPS[i].exec) ? 1 : 0;
            }
        }
        cJSON_AddNumberToObject(out, "stopped", n);
        ESP_LOGI(TAG, "animate %s: stopped %d", id, n);
    } else if (p->exec == value_exec && !has_value(obj)) {
        ue_fail(&ctx, "'value' can only be animated on bar, slider, arc or spinbox");
    } else {
        anim_start(obj, p, spec, out, &ctx);
    }
    ui_unlock();
    if (ctx.failed) {
        cJSON_Delete(out);
        return NULL;
    }
    return out;
}
