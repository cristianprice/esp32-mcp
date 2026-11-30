/**
 * @file ue_w_value.c
 * @brief Value / indicator widgets for the UI engine: bar, slider, arc, spinbox, scale,
 *        led, spinner.
 */
#include <string.h>
#include "esp_log.h"
#include "ue_internal.h"

static const char *TAG = "ue_value";

/** Reads "min"/"max"; returns true if either is present (missing ones keep @p cur). */
static bool get_range(const cJSON *node, int32_t *min, int32_t *max, ue_ctx_t *ctx)
{
    bool a = ue_get_int(node, "min", min, ctx);
    bool b = ue_get_int(node, "max", max, ctx);
    if ((a || b) && *min >= *max) {
        ue_warn(ctx, "'min' must be less than 'max'");
        return false;
    }
    return a || b;
}

/* ---- bar / slider ------------------------------------------------------- */

#if LV_USE_BAR
static const ue_enum_t BAR_MODES[] = {
    {"normal", LV_BAR_MODE_NORMAL}, {"symmetrical", LV_BAR_MODE_SYMMETRICAL},
    {"range", LV_BAR_MODE_RANGE}, {NULL, 0},
};
static const ue_enum_t BAR_ORIENT[] = {
    {"auto", LV_BAR_ORIENTATION_AUTO}, {"horizontal", LV_BAR_ORIENTATION_HORIZONTAL},
    {"vertical", LV_BAR_ORIENTATION_VERTICAL}, {NULL, 0},
};

static lv_obj_t *bar_create(lv_obj_t *parent)
{
    return lv_bar_create(parent);
}

static void bar_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *j;
    int e;
    int32_t v, min = lv_bar_get_min_value(obj), max = lv_bar_get_max_value(obj);
    lv_anim_enable_t anim = ue_get_anim(node, ctx);
    if (get_range(node, &min, &max, ctx)) {
        lv_bar_set_range(obj, min, max);
    }
    if ((j = ue_get(node, "mode")) && ue_enum(j, BAR_MODES, &e, ctx, "mode")) {
        lv_bar_set_mode(obj, (lv_bar_mode_t)e);
    }
    if ((j = ue_get(node, "orientation")) && ue_enum(j, BAR_ORIENT, &e, ctx, "orientation")) {
        lv_bar_set_orientation(obj, (lv_bar_orientation_t)e);
    }
    if (ue_get_int(node, "start_value", &v, ctx)) {
        lv_bar_set_start_value(obj, v, anim);
    }
    if (ue_get_int(node, "value", &v, ctx)) {
        lv_bar_set_value(obj, v, anim);
    }
}

static void bar_describe(lv_obj_t *obj, cJSON *out)
{
    cJSON_AddNumberToObject(out, "value", lv_bar_get_value(obj));
    cJSON_AddNumberToObject(out, "min", lv_bar_get_min_value(obj));
    cJSON_AddNumberToObject(out, "max", lv_bar_get_max_value(obj));
    if (lv_bar_get_mode(obj) == LV_BAR_MODE_RANGE) {
        cJSON_AddNumberToObject(out, "start_value", lv_bar_get_start_value(obj));
    }
}

static const char *const BAR_PROPS[] = {"value", "start_value", "min", "max", "mode",
                                        "orientation", "anim", NULL};
#endif

#if LV_USE_SLIDER
static const ue_enum_t SLIDER_MODES[] = {
    {"normal", LV_SLIDER_MODE_NORMAL}, {"symmetrical", LV_SLIDER_MODE_SYMMETRICAL},
    {"range", LV_SLIDER_MODE_RANGE}, {NULL, 0},
};
static const ue_enum_t SLIDER_ORIENT[] = {
    {"auto", LV_SLIDER_ORIENTATION_AUTO}, {"horizontal", LV_SLIDER_ORIENTATION_HORIZONTAL},
    {"vertical", LV_SLIDER_ORIENTATION_VERTICAL}, {NULL, 0},
};

static lv_obj_t *slider_create(lv_obj_t *parent)
{
    return lv_slider_create(parent);
}

static void slider_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *j;
    int e;
    int32_t v, min = lv_slider_get_min_value(obj), max = lv_slider_get_max_value(obj);
    lv_anim_enable_t anim = ue_get_anim(node, ctx);
    if (get_range(node, &min, &max, ctx)) {
        lv_slider_set_range(obj, min, max);
    }
    if ((j = ue_get(node, "mode")) && ue_enum(j, SLIDER_MODES, &e, ctx, "mode")) {
        lv_slider_set_mode(obj, (lv_slider_mode_t)e);
    }
    if ((j = ue_get(node, "orientation")) &&
        ue_enum(j, SLIDER_ORIENT, &e, ctx, "orientation")) {
        lv_slider_set_orientation(obj, (lv_slider_orientation_t)e);
    }
    if (ue_get_int(node, "start_value", &v, ctx)) {
        lv_slider_set_start_value(obj, v, anim);
    }
    if (ue_get_int(node, "value", &v, ctx)) {
        lv_slider_set_value(obj, v, anim);
    }
}

static void slider_describe(lv_obj_t *obj, cJSON *out)
{
    cJSON_AddNumberToObject(out, "value", lv_slider_get_value(obj));
    cJSON_AddNumberToObject(out, "min", lv_slider_get_min_value(obj));
    cJSON_AddNumberToObject(out, "max", lv_slider_get_max_value(obj));
    if (lv_slider_get_mode(obj) == LV_SLIDER_MODE_RANGE) {
        cJSON_AddNumberToObject(out, "start_value", lv_slider_get_left_value(obj));
    }
}

#define SLIDER_PROPS BAR_PROPS
#endif

/* ---- arc ---------------------------------------------------------------- */

#if LV_USE_ARC
static const ue_enum_t ARC_MODES[] = {
    {"normal", LV_ARC_MODE_NORMAL}, {"symmetrical", LV_ARC_MODE_SYMMETRICAL},
    {"reverse", LV_ARC_MODE_REVERSE}, {NULL, 0},
};

static lv_obj_t *arc_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_arc_create(parent);
    lv_obj_set_size(o, 150, 150);
    return o;
}

static void arc_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *j;
    int e;
    bool b;
    int32_t v, a0, a1, min = lv_arc_get_min_value(obj), max = lv_arc_get_max_value(obj);
    if (get_range(node, &min, &max, ctx)) {
        lv_arc_set_range(obj, min, max);
    }
    if ((j = ue_get(node, "mode")) && ue_enum(j, ARC_MODES, &e, ctx, "mode")) {
        lv_arc_set_mode(obj, (lv_arc_mode_t)e);
    }
    if (ue_get_int(node, "rotation", &v, ctx)) {
        lv_arc_set_rotation(obj, v);
    }
    a0 = (int32_t)lv_arc_get_bg_angle_start(obj);
    a1 = (int32_t)lv_arc_get_bg_angle_end(obj);
    bool s = ue_get_int(node, "bg_start_angle", &a0, ctx);
    bool t = ue_get_int(node, "bg_end_angle", &a1, ctx);
    if (s || t) {
        lv_arc_set_bg_angles(obj, a0, a1);
    }
    if (ue_get_int(node, "value", &v, ctx)) {
        lv_arc_set_value(obj, v);
    }
    if (ue_get_bool(node, "knob", &b, ctx)) {
        /* Hiding the knob also makes the arc read-only (a gauge). */
        lv_obj_set_style_opa(obj, b ? LV_OPA_COVER : LV_OPA_TRANSP, LV_PART_KNOB);
        if (b) {
            lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
        } else {
            lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
        }
    }
}

static void arc_describe(lv_obj_t *obj, cJSON *out)
{
    cJSON_AddNumberToObject(out, "value", lv_arc_get_value(obj));
    cJSON_AddNumberToObject(out, "min", lv_arc_get_min_value(obj));
    cJSON_AddNumberToObject(out, "max", lv_arc_get_max_value(obj));
}

static const char *const ARC_PROPS[] = {"value", "min", "max", "mode", "rotation",
                                        "bg_start_angle", "bg_end_angle", "knob", NULL};
#endif

/* ---- spinbox ------------------------------------------------------------ */

#if LV_USE_SPINBOX
static lv_obj_t *spinbox_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_spinbox_create(parent);
    lv_obj_set_width(o, 120);
    return o;
}

static void spinbox_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    int32_t v, min = INT16_MIN, max = INT16_MAX, digits = 5, dec = 0;
    bool b;
    bool d = ue_get_int(node, "digits", &digits, ctx);
    bool p = ue_get_int(node, "decimals", &dec, ctx);
    if (d || p) {
        digits = digits < 1 ? 1 : digits > 10 ? 10 : digits;
        dec = dec < 0 || dec >= digits ? 0 : dec;
        /* sep_pos counts digits before the separator; 0 means none. */
        lv_spinbox_set_digit_format(obj, (uint32_t)digits, dec ? (uint32_t)(digits - dec) : 0);
    }
    bool a = ue_get_int(node, "min", &min, ctx);
    bool c = ue_get_int(node, "max", &max, ctx);
    if (a || c) {
        if (min >= max) {
            ue_warn(ctx, "'min' must be less than 'max'");
        } else {
            lv_spinbox_set_range(obj, min, max);
        }
    }
    if (ue_get_int(node, "step", &v, ctx)) {
        lv_spinbox_set_step(obj, (uint32_t)(v < 1 ? 1 : v));
    }
    if (ue_get_bool(node, "rollover", &b, ctx)) {
        lv_spinbox_set_rollover(obj, b);
    }
    if (ue_get_int(node, "value", &v, ctx)) {
        lv_spinbox_set_value(obj, v);
    }
}

static void spinbox_describe(lv_obj_t *obj, cJSON *out)
{
    cJSON_AddNumberToObject(out, "value", lv_spinbox_get_value(obj));
}

static bool spinbox_call(lv_obj_t *obj, const char *method, const cJSON *args, cJSON *out,
                         ue_ctx_t *ctx)
{
    (void)args;
    (void)ctx;
    if (strcmp(method, "increment") == 0) {
        lv_spinbox_increment(obj);
    } else if (strcmp(method, "decrement") == 0) {
        lv_spinbox_decrement(obj);
    } else {
        return false;
    }
    cJSON_AddNumberToObject(out, "value", lv_spinbox_get_value(obj));
    return true;
}

static const char *const SPINBOX_PROPS[] = {"value", "min", "max", "step", "digits",
                                            "decimals", "rollover", NULL};
static const char *const SPINBOX_METHODS[] = {"increment() - by step", "decrement()", NULL};
#endif

/* ---- scale -------------------------------------------------------------- */

#if LV_USE_SCALE
static const ue_enum_t SCALE_MODES[] = {
    {"horizontal_top", LV_SCALE_MODE_HORIZONTAL_TOP},
    {"horizontal_bottom", LV_SCALE_MODE_HORIZONTAL_BOTTOM},
    {"vertical_left", LV_SCALE_MODE_VERTICAL_LEFT},
    {"vertical_right", LV_SCALE_MODE_VERTICAL_RIGHT},
    {"round_inner", LV_SCALE_MODE_ROUND_INNER},
    {"round_outer", LV_SCALE_MODE_ROUND_OUTER},
    {NULL, 0},
};

typedef struct {
    int n;
    lv_style_t styles[];
} scale_styles_t;

static void scale_styles_free(void *p)
{
    scale_styles_t *s = p;
    for (int i = 0; i < s->n; i++) {
        lv_style_reset(&s->styles[i]);
    }
    lv_free(s);
}

static lv_obj_t *scale_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_scale_create(parent);
    lv_obj_set_size(o, 200, 40);
    lv_scale_set_label_show(o, true);
    return o;
}

static void scale_labels(lv_obj_t *obj, const cJSON *arr, ue_ctx_t *ctx)
{
    if (!cJSON_IsArray(arr)) {
        ue_warn(ctx, "'labels' must be an array of strings (one per major tick)");
        return;
    }
    int n = cJSON_GetArraySize(arr);
    size_t bytes = sizeof(char *) * (size_t)(n + 1);
    const cJSON *it;
    cJSON_ArrayForEach(it, arr) {
        if (!cJSON_IsString(it)) {
            ue_warn(ctx, "'labels' entries must be strings");
            return;
        }
        bytes += strlen(it->valuestring) + 1;
    }
    const char **src = lv_malloc(bytes);
    if (!src) {
        ue_warn(ctx, "out of memory for labels");
        return;
    }
    char *str = (char *)(src + n + 1);
    int i = 0;
    cJSON_ArrayForEach(it, arr) {
        size_t l = strlen(it->valuestring) + 1;
        memcpy(str, it->valuestring, l);
        src[i++] = str;
        str += l;
    }
    src[n] = NULL;
    lv_scale_set_text_src(obj, src);
    ue_own(obj, UE_OWN_WIDGET, src, NULL);
}

static void scale_sections(lv_obj_t *obj, const cJSON *arr, ue_ctx_t *ctx)
{
    ue_meta_t *m = ue_meta(obj);
    if (m && m->owned[UE_OWN_WIDGET2].p) {
        ue_warn(ctx, "'sections' can only be set once; re-render the scale to change them");
        return;
    }
    if (!cJSON_IsArray(arr)) {
        ue_warn(ctx, "'sections' must be an array of {min, max, color, width}");
        return;
    }
    int n = cJSON_GetArraySize(arr);
    if (n == 0) {
        return;
    }
    scale_styles_t *ss = lv_zalloc(sizeof(*ss) + sizeof(lv_style_t) * (size_t)n);
    if (!ss) {
        ue_warn(ctx, "out of memory for sections");
        return;
    }
    ss->n = n;
    int i = 0;
    const cJSON *it;
    cJSON_ArrayForEach(it, arr) {
        lv_style_t *st = &ss->styles[i];
        lv_style_init(st);
        int32_t min = 0, max = 0, w;
        ue_get_int(it, "min", &min, ctx);
        ue_get_int(it, "max", &max, ctx);
        lv_color_t c;
        const cJSON *cj = ue_get(it, "color");
        if (cj && ue_parse_color(cj, &c)) {
            lv_style_set_line_color(st, c);
            lv_style_set_arc_color(st, c);
            lv_style_set_text_color(st, c);
        } else if (cj) {
            ue_warn(ctx, "sections[%d].color invalid", i);
        }
        if (ue_get_int(it, "width", &w, ctx)) {
            lv_style_set_line_width(st, w);
            lv_style_set_arc_width(st, w);
        }
        lv_scale_section_t *sec = lv_scale_add_section(obj);
        if (!sec) {
            ue_warn(ctx, "out of memory for sections");
            break;
        }
        lv_scale_set_section_range(obj, sec, min, max);
        lv_scale_set_section_style_main(obj, sec, st);
        lv_scale_set_section_style_indicator(obj, sec, st);
        lv_scale_set_section_style_items(obj, sec, st);
        i++;
    }
    ue_own(obj, UE_OWN_WIDGET2, ss, scale_styles_free);
    ESP_LOGD(TAG, "scale: %d sections", n);
}

static void scale_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *j;
    int e;
    bool b;
    int32_t v, min = 0, max = 100;
    if ((j = ue_get(node, "mode")) && ue_enum(j, SCALE_MODES, &e, ctx, "mode")) {
        lv_scale_set_mode(obj, (lv_scale_mode_t)e);
        if (e == LV_SCALE_MODE_ROUND_INNER || e == LV_SCALE_MODE_ROUND_OUTER) {
            if (!ue_get(node, "w") && !ue_get(node, "h")) {
                lv_obj_set_size(obj, 150, 150);
            }
        }
    }
    bool a = ue_get_int(node, "min", &min, ctx);
    bool c = ue_get_int(node, "max", &max, ctx);
    if (a || c) {
        lv_scale_set_range(obj, min, max);
    }
    if (ue_get_int(node, "total_ticks", &v, ctx)) {
        lv_scale_set_total_tick_count(obj, (uint32_t)(v < 2 ? 2 : v));
    }
    if (ue_get_int(node, "major_every", &v, ctx)) {
        lv_scale_set_major_tick_every(obj, (uint32_t)(v < 1 ? 1 : v));
    }
    if (ue_get_bool(node, "show_labels", &b, ctx)) {
        lv_scale_set_label_show(obj, b);
    }
    if (ue_get_int(node, "angle_range", &v, ctx)) {
        lv_scale_set_angle_range(obj, (uint32_t)(v < 0 ? 0 : v > 360 ? 360 : v));
    }
    if (ue_get_int(node, "rotation", &v, ctx)) {
        lv_scale_set_rotation(obj, v);
    }
    if ((j = ue_get(node, "labels"))) {
        scale_labels(obj, j, ctx);
    }
    if ((j = ue_get(node, "sections"))) {
        scale_sections(obj, j, ctx);
    }
}

static const char *const SCALE_PROPS[] = {"mode", "min", "max", "total_ticks", "major_every",
                                          "show_labels", "angle_range", "rotation", "labels",
                                          "sections", NULL};
#endif

/* ---- led / spinner ------------------------------------------------------ */

#if LV_USE_LED
static lv_obj_t *led_create(lv_obj_t *parent)
{
    return lv_led_create(parent);
}

static void led_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *j;
    lv_color_t c;
    int32_t v;
    bool b;
    if ((j = ue_get(node, "color"))) {
        if (ue_parse_color(j, &c)) {
            lv_led_set_color(obj, c);
        } else {
            ue_warn(ctx, "'color' invalid");
        }
    }
    if (ue_get_int(node, "brightness", &v, ctx)) {
        lv_led_set_brightness(obj, (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v));
    }
    if (ue_get_bool(node, "on", &b, ctx)) {
        if (b) {
            lv_led_on(obj);
        } else {
            lv_led_off(obj);
        }
    }
}

static void led_describe(lv_obj_t *obj, cJSON *out)
{
    cJSON_AddNumberToObject(out, "brightness", lv_led_get_brightness(obj));
}

static bool led_call(lv_obj_t *obj, const char *method, const cJSON *args, cJSON *out,
                     ue_ctx_t *ctx)
{
    (void)args;
    (void)ctx;
    if (strcmp(method, "toggle") != 0) {
        return false;
    }
    lv_led_toggle(obj);
    cJSON_AddNumberToObject(out, "brightness", lv_led_get_brightness(obj));
    return true;
}

static const char *const LED_PROPS[] = {"color", "brightness", "on", NULL};
static const char *const LED_METHODS[] = {"toggle()", NULL};
#endif

#if LV_USE_SPINNER
static lv_obj_t *spinner_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_spinner_create(parent);
    lv_obj_set_size(o, 60, 60);
    return o;
}

static void spinner_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    int32_t t = 1000, a = 200;
    bool x = ue_get_int(node, "duration", &t, ctx);
    bool y = ue_get_int(node, "arc_angle", &a, ctx);
    if (x || y) {
        lv_spinner_set_anim_params(obj, (uint32_t)(t < 100 ? 100 : t),
                                   (uint32_t)(a < 10 ? 10 : a > 350 ? 350 : a));
    }
}

static const char *const SPINNER_PROPS[] = {"duration", "arc_angle", NULL};
#endif

/* ---- Registry ----------------------------------------------------------- */

static const ue_widget_t WIDGETS[] = {
#if LV_USE_BAR
    {"bar", "Progress bar: value, min, max, mode normal|symmetrical|range, orientation, anim.",
     bar_create, bar_apply, bar_describe, BAR_PROPS},
#endif
#if LV_USE_SLIDER
    {"slider", "Draggable slider: value, min, max, mode, orientation, anim.", slider_create,
     slider_apply, slider_describe, SLIDER_PROPS},
#endif
#if LV_USE_ARC
    {"arc", "Arc / gauge: value, min, max, rotation, bg_start_angle, bg_end_angle; knob:false = read-only.",
     arc_create, arc_apply, arc_describe, ARC_PROPS},
#endif
#if LV_USE_SPINBOX
    {"spinbox", "Numeric input: value, min, max, step, digits, decimals, rollover.",
     spinbox_create, spinbox_apply, spinbox_describe, SPINBOX_PROPS, .call = spinbox_call,
     .methods = SPINBOX_METHODS},
#endif
#if LV_USE_SCALE
    {"scale", "Ticks + labels: mode, min, max, total_ticks, major_every, labels[], sections[{min,max,color,width}] (render-only).",
     scale_create, scale_apply, NULL, SCALE_PROPS},
#endif
#if LV_USE_LED
    {"led", "Indicator light: color, brightness 0-255, on.", led_create, led_apply,
     led_describe, LED_PROPS, .call = led_call, .methods = LED_METHODS},
#endif
#if LV_USE_SPINNER
    {"spinner", "Busy indicator: duration (ms), arc_angle (deg).", spinner_create,
     spinner_apply, NULL, SPINNER_PROPS},
#endif
};

size_t ue_widgets_value(const ue_widget_t **out)
{
    *out = WIDGETS;
    return sizeof(WIDGETS) / sizeof(WIDGETS[0]);
}
