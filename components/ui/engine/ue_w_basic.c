/**
 * @file ue_w_basic.c
 * @brief Containers, text and button widgets for the UI engine.
 */
#include <string.h>
#include "esp_log.h"
#include "ue_internal.h"

static const char *TAG = "ue_basic";

static void label_text(lv_obj_t *obj, const char *s)
{
    lv_label_set_text(obj, s);
}

/* ---- obj / container ---------------------------------------------------- */

static lv_obj_t *obj_create(lv_obj_t *parent)
{
    return lv_obj_create(parent);
}

static lv_obj_t *container_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    return o;
}

static const char *const NO_PROPS[] = {NULL};

/* ---- label -------------------------------------------------------------- */

static const ue_enum_t LONG_MODES[] = {
    {"wrap", LV_LABEL_LONG_MODE_WRAP},
    {"dots", LV_LABEL_LONG_MODE_DOTS},
    {"scroll", LV_LABEL_LONG_MODE_SCROLL},
    {"scroll_circular", LV_LABEL_LONG_MODE_SCROLL_CIRCULAR},
    {"clip", LV_LABEL_LONG_MODE_CLIP},
    {NULL, 0},
};

static lv_obj_t *label_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_label_create(parent);
    lv_label_set_text(o, "");
    return o;
}

static void label_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const char *s;
    const cJSON *j;
    int e;
    if ((j = ue_get(node, "long_mode")) && ue_enum(j, LONG_MODES, &e, ctx, "long_mode")) {
        lv_label_set_long_mode(obj, (lv_label_long_mode_t)e);
    }
    if ((s = ue_get_str(node, "text", ctx))) {
        ue_set_text(obj, s, label_text);
    }
}

static void label_describe(lv_obj_t *obj, cJSON *out)
{
    cJSON_AddStringToObject(out, "text", lv_label_get_text(obj));
}

static const char *const LABEL_PROPS[] = {"text", "long_mode", NULL};

/* ---- span --------------------------------------------------------------- */

#if LV_USE_SPAN
static const ue_enum_t SPAN_MODES[] = {
    {"fixed", LV_SPAN_MODE_FIXED}, {"expand", LV_SPAN_MODE_EXPAND},
    {"break", LV_SPAN_MODE_BREAK}, {NULL, 0},
};
static const ue_enum_t SPAN_OVERFLOWS[] = {
    {"clip", LV_SPAN_OVERFLOW_CLIP}, {"ellipsis", LV_SPAN_OVERFLOW_ELLIPSIS}, {NULL, 0},
};
static const ue_enum_t DECORS[] = {
    {"none", LV_TEXT_DECOR_NONE}, {"underline", LV_TEXT_DECOR_UNDERLINE},
    {"strikethrough", LV_TEXT_DECOR_STRIKETHROUGH}, {NULL, 0},
};

static lv_obj_t *span_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_spangroup_create(parent);
    lv_obj_set_width(o, lv_pct(100));
    lv_spangroup_set_mode(o, LV_SPAN_MODE_BREAK);
    return o;
}

static void span_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *j;
    int e;
    int32_t v;
    if ((j = ue_get(node, "mode")) && ue_enum(j, SPAN_MODES, &e, ctx, "mode")) {
        lv_spangroup_set_mode(obj, (lv_span_mode_t)e);
    }
    if ((j = ue_get(node, "overflow")) && ue_enum(j, SPAN_OVERFLOWS, &e, ctx, "overflow")) {
        lv_spangroup_set_overflow(obj, (lv_span_overflow_t)e);
    }
    if (ue_get_int(node, "max_lines", &v, ctx)) {
        lv_spangroup_set_max_lines(obj, v);
    }
    if (!(j = ue_get(node, "spans"))) {
        return;
    }
    if (!cJSON_IsArray(j)) {
        ue_warn(ctx, "'spans' must be an array of {text, color, font_size, decor, opa}");
        return;
    }
    while (lv_spangroup_get_span_count(obj) > 0) {
        lv_spangroup_delete_span(obj, lv_spangroup_get_child(obj, 0));
    }
    const cJSON *it;
    int i = 0;
    cJSON_ArrayForEach(it, j) {
        const char *text = cJSON_IsString(it) ? it->valuestring : ue_get_str(it, "text", ctx);
        if (!text) {
            ue_warn(ctx, "spans[%d] needs 'text'", i);
            i++;
            continue;
        }
        lv_span_t *sp = lv_spangroup_add_span(obj);
        if (!sp) {
            ue_warn(ctx, "out of memory for spans");
            break;
        }
        char *x = ue_text_expand(text);
        lv_span_set_text(sp, x ? x : text);
        lv_free(x);
        lv_style_t *st = lv_span_get_style(sp);
        const cJSON *p;
        lv_color_t c;
        lv_opa_t o;
        if ((p = ue_get(it, "color"))) {
            if (ue_parse_color(p, &c)) {
                lv_style_set_text_color(st, c);
            } else {
                ue_warn(ctx, "spans[%d].color invalid", i);
            }
        }
        if ((p = ue_get(it, "font_size")) && cJSON_IsNumber(p)) {
            lv_style_set_text_font(st, ue_font_nearest((int)p->valuedouble));
        }
        if ((p = ue_get(it, "opa")) && ue_parse_opa(p, &o)) {
            lv_style_set_text_opa(st, o);
        }
        if ((p = ue_get(it, "decor")) && ue_enum(p, DECORS, &e, ctx, "decor")) {
            lv_style_set_text_decor(st, (lv_text_decor_t)e);
        }
        if ((p = ue_get(it, "letter_space")) && cJSON_IsNumber(p)) {
            lv_style_set_text_letter_space(st, (int32_t)p->valuedouble);
        }
        i++;
    }
    lv_spangroup_refresh(obj);
}

static void span_describe(lv_obj_t *obj, cJSON *out)
{
    cJSON *a = cJSON_AddArrayToObject(out, "spans");
    uint32_t n = lv_spangroup_get_span_count(obj);
    for (uint32_t i = 0; i < n; i++) {
        lv_span_t *sp = lv_spangroup_get_child(obj, (int32_t)i);
        cJSON_AddItemToArray(a, cJSON_CreateString(lv_span_get_text(sp)));
    }
}

static const char *const SPAN_PROPS[] = {"spans", "mode", "overflow", "max_lines", NULL};
#endif

/* ---- textarea ----------------------------------------------------------- */

#if LV_USE_TEXTAREA
static lv_obj_t *textarea_create(lv_obj_t *parent)
{
    return lv_textarea_create(parent);
}

static void ta_text(lv_obj_t *obj, const char *s)
{
    lv_textarea_set_text(obj, s);
}

static void ta_placeholder(lv_obj_t *obj, const char *s)
{
    lv_textarea_set_placeholder_text(obj, s);
}

static void textarea_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const char *s;
    bool b;
    int32_t v;
    if (ue_get_bool(node, "one_line", &b, ctx)) {
        lv_textarea_set_one_line(obj, b);
    }
    if (ue_get_bool(node, "password", &b, ctx)) {
        lv_textarea_set_password_mode(obj, b);
    }
    if (ue_get_int(node, "max_length", &v, ctx)) {
        lv_textarea_set_max_length(obj, (uint32_t)(v < 0 ? 0 : v));
    }
    if ((s = ue_get_str(node, "accepted_chars", ctx))) {
        /* LVGL keeps the pointer, so the engine owns the copy. */
        size_t n = strlen(s) + 1;
        char *copy = lv_malloc(n);
        if (copy) {
            memcpy(copy, s, n);
            lv_textarea_set_accepted_chars(obj, copy);
            ue_own(obj, UE_OWN_WIDGET, copy, NULL);
        }
    }
    if ((s = ue_get_str(node, "placeholder", ctx))) {
        ue_set_text(obj, s, ta_placeholder);
    }
    if ((s = ue_get_str(node, "text", ctx))) {
        ue_set_text(obj, s, ta_text);
    }
}

static void textarea_describe(lv_obj_t *obj, cJSON *out)
{
    cJSON_AddStringToObject(out, "text", lv_textarea_get_text(obj));
}

static bool textarea_call(lv_obj_t *obj, const char *method, const cJSON *args, cJSON *out,
                          ue_ctx_t *ctx)
{
    int32_t v;
    if (strcmp(method, "add_text") == 0) {
        const char *s = ue_get_str(args, "text", ctx);
        if (!s) {
            ue_fail(ctx, "add_text needs 'text'");
            return true;
        }
        ue_set_text(obj, s, lv_textarea_add_text);
    } else if (strcmp(method, "delete_char") == 0) {
        int32_t n = 1;
        ue_get_int(args, "count", &n, ctx);
        while (n-- > 0) {
            lv_textarea_delete_char(obj);
        }
    } else if (strcmp(method, "set_cursor") == 0) {
        if (!ue_get_int(args, "pos", &v, ctx)) {
            ue_fail(ctx, "set_cursor needs 'pos' (LV_TEXTAREA_CURSOR_LAST = end: use -1)");
            return true;
        }
        lv_textarea_set_cursor_pos(obj, v < 0 ? LV_TEXTAREA_CURSOR_LAST : v);
    } else if (strcmp(method, "clear") == 0) {
        lv_textarea_set_text(obj, "");
    } else {
        return false;
    }
    cJSON_AddStringToObject(out, "text", lv_textarea_get_text(obj));
    return true;
}

static const char *const TEXTAREA_PROPS[] = {"text", "placeholder", "one_line", "password",
                                             "max_length", "accepted_chars", NULL};
static const char *const TEXTAREA_METHODS[] = {
    "add_text(text) - insert at the cursor", "delete_char(count=1) - backspace",
    "set_cursor(pos; -1 = end)", "clear()", NULL};
#endif

/* ---- arclabel ----------------------------------------------------------- */

#if LV_USE_ARCLABEL
static const ue_enum_t ARC_DIRS[] = {
    {"clockwise", LV_ARCLABEL_DIR_CLOCKWISE},
    {"counter_clockwise", LV_ARCLABEL_DIR_COUNTER_CLOCKWISE},
    {NULL, 0},
};

static lv_obj_t *arclabel_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_arclabel_create(parent);
    lv_obj_set_size(o, 200, 200);
    lv_arclabel_set_radius(o, 90);
    lv_arclabel_set_angle_start(o, 180);
    lv_arclabel_set_angle_size(o, 180);
    return o;
}

static void arclabel_text(lv_obj_t *obj, const char *s)
{
    lv_arclabel_set_text(obj, s);
}

static void arclabel_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const char *s;
    const cJSON *j;
    int32_t v;
    int e;
    bool b;
    if (ue_get_int(node, "radius", &v, ctx)) {
        lv_arclabel_set_radius(obj, (uint32_t)(v < 0 ? 0 : v));
    }
    if (ue_get_int(node, "angle_start", &v, ctx)) {
        lv_arclabel_set_angle_start(obj, v);
    }
    if (ue_get_int(node, "angle_size", &v, ctx)) {
        lv_arclabel_set_angle_size(obj, v);
    }
    if ((j = ue_get(node, "dir")) && ue_enum(j, ARC_DIRS, &e, ctx, "dir")) {
        lv_arclabel_set_dir(obj, (lv_arclabel_dir_t)e);
    }
    if (ue_get_bool(node, "recolor", &b, ctx)) {
        lv_arclabel_set_recolor(obj, b);
    }
    if ((s = ue_get_str(node, "text", ctx))) {
        ue_set_text(obj, s, arclabel_text);
    }
}

static const char *const ARCLABEL_PROPS[] = {"text", "radius", "angle_start", "angle_size",
                                             "dir", "recolor", NULL};
#endif

/* ---- button ------------------------------------------------------------- */

static lv_obj_t *button_label(lv_obj_t *btn, bool create)
{
    lv_obj_t *l = lv_obj_get_child_by_type(btn, 0, &lv_label_class);
    if (!l && create) {
        l = lv_label_create(btn);
        lv_obj_center(l);
    }
    return l;
}

static lv_obj_t *button_create(lv_obj_t *parent)
{
    return lv_button_create(parent);
}

static void button_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const char *s;
    bool b;
    if (ue_get_bool(node, "checkable", &b, ctx)) {
        if (b) {
            lv_obj_add_flag(obj, LV_OBJ_FLAG_CHECKABLE);
        } else {
            lv_obj_remove_flag(obj, LV_OBJ_FLAG_CHECKABLE);
        }
    }
    if ((s = ue_get_str(node, "text", ctx))) {
        lv_obj_t *l = button_label(obj, true);
        if (l) {
            ue_set_text(l, s, label_text);
        }
    }
}

static void button_describe(lv_obj_t *obj, cJSON *out)
{
    lv_obj_t *l = button_label(obj, false);
    if (l) {
        cJSON_AddStringToObject(out, "text", lv_label_get_text(l));
    }
}

static const char *const BUTTON_PROPS[] = {"text", "checkable", NULL};

/* ---- buttonmatrix ------------------------------------------------------- */

#if LV_USE_BUTTONMATRIX
static const ue_enum_t BTNM_CTRL[] = {
    {"hidden", LV_BUTTONMATRIX_CTRL_HIDDEN},
    {"no_repeat", LV_BUTTONMATRIX_CTRL_NO_REPEAT},
    {"disabled", LV_BUTTONMATRIX_CTRL_DISABLED},
    {"checkable", LV_BUTTONMATRIX_CTRL_CHECKABLE},
    {"checked", LV_BUTTONMATRIX_CTRL_CHECKED},
    {"click_trig", LV_BUTTONMATRIX_CTRL_CLICK_TRIG},
    {"popover", LV_BUTTONMATRIX_CTRL_POPOVER},
    {"recolor", LV_BUTTONMATRIX_CTRL_RECOLOR},
    {NULL, 0},
};
#define BTNM_CTRL_ALL                                                                         \
    (LV_BUTTONMATRIX_CTRL_HIDDEN | LV_BUTTONMATRIX_CTRL_NO_REPEAT |                          \
     LV_BUTTONMATRIX_CTRL_DISABLED | LV_BUTTONMATRIX_CTRL_CHECKABLE |                        \
     LV_BUTTONMATRIX_CTRL_CHECKED | LV_BUTTONMATRIX_CTRL_CLICK_TRIG |                        \
     LV_BUTTONMATRIX_CTRL_POPOVER | LV_BUTTONMATRIX_CTRL_RECOLOR)

static lv_obj_t *buttonmatrix_create(lv_obj_t *parent)
{
    return lv_buttonmatrix_create(parent);
}

/** Builds one allocation: [ptr array + "" terminator][strings]. */
static const char **build_map(const cJSON *arr, uint32_t *buttons, ue_ctx_t *ctx)
{
    int n = cJSON_GetArraySize(arr);
    size_t bytes = sizeof(char *) * (size_t)(n + 1) + 1;
    const cJSON *it;
    cJSON_ArrayForEach(it, arr) {
        const char *s = cJSON_GetStringValue(it);
        if (!s) {
            ue_warn(ctx, "'map' entries must be strings (\"\\n\" starts a new row)");
            return NULL;
        }
        bytes += strlen(s) + 1;
    }
    const char **map = lv_malloc(bytes);
    if (!map) {
        return NULL;
    }
    char *str = (char *)(map + n + 1);
    int i = 0;
    *buttons = 0;
    cJSON_ArrayForEach(it, arr) {
        char *x = ue_text_expand(it->valuestring);
        const char *s = x ? x : it->valuestring;
        size_t l = strlen(s) + 1;
        memcpy(str, s, l);
        lv_free(x);
        map[i++] = str;
        if (strcmp(str, "\n") != 0) {
            (*buttons)++;
        }
        str += l;
    }
    *str = '\0';
    map[n] = str;
    return map;
}

static uint32_t btnm_count(lv_obj_t *obj)
{
    uint32_t n = 0;
    const char *const *map = lv_buttonmatrix_get_map(obj);
    for (; map && map[0] && map[0][0]; map++) {
        if (strcmp(map[0], "\n") != 0) {
            n++;
        }
    }
    return n;
}

static void buttonmatrix_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *j;
    bool b;
    if ((j = ue_get(node, "map"))) {
        uint32_t buttons = 0;
        const char **map = NULL;
        if (!cJSON_IsArray(j) || cJSON_GetArraySize(j) == 0) {
            ue_warn(ctx, "'map' must be a non-empty array of labels, e.g. [\"1\",\"2\",\"\\n\",\"3\"]");
        } else if ((map = build_map(j, &buttons, ctx))) {
            lv_buttonmatrix_set_map(obj, map);
            ue_own(obj, UE_OWN_WIDGET, map, NULL);
            ESP_LOGD(TAG, "buttonmatrix map: %u buttons", (unsigned)buttons);
        }
    }
    /* Before ctrl: enabling it re-checks button 0 only, dropping other "checked" flags. */
    if (ue_get_bool(node, "one_checked", &b, ctx)) {
        lv_buttonmatrix_set_one_checked(obj, b);
    }
    uint32_t count = btnm_count(obj);
    if ((j = ue_get(node, "ctrl"))) {
        if (!cJSON_IsArray(j)) {
            ue_warn(ctx, "'ctrl' must be an array (one entry per button) of flag arrays");
        } else {
            if ((uint32_t)cJSON_GetArraySize(j) != count) {
                ue_warn(ctx, "'ctrl' has %d entries but there are %u buttons",
                        cJSON_GetArraySize(j), (unsigned)count);
            }
            lv_buttonmatrix_clear_button_ctrl_all(obj, BTNM_CTRL_ALL);
            uint32_t i = 0;
            const cJSON *it;
            cJSON_ArrayForEach(it, j) {
                if (i >= count) {
                    break;
                }
                int acc = 0, e;
                if (cJSON_IsArray(it)) {
                    const cJSON *f;
                    cJSON_ArrayForEach(f, it) {
                        if (ue_enum(f, BTNM_CTRL, &e, ctx, "ctrl")) {
                            acc |= e;
                        }
                    }
                } else if (cJSON_IsString(it) && ue_enum(it, BTNM_CTRL, &e, ctx, "ctrl")) {
                    acc = e;
                }
                if (acc) {
                    lv_buttonmatrix_set_button_ctrl(obj, i, (lv_buttonmatrix_ctrl_t)acc);
                }
                i++;
            }
        }
    }
    if ((j = ue_get(node, "widths"))) {
        if (!cJSON_IsArray(j)) {
            ue_warn(ctx, "'widths' must be an array of 1..15 (relative widths per button)");
        } else {
            uint32_t i = 0;
            const cJSON *it;
            cJSON_ArrayForEach(it, j) {
                if (i >= count) {
                    ue_warn(ctx, "'widths' has more entries than buttons");
                    break;
                }
                int w = cJSON_IsNumber(it) ? (int)it->valuedouble : 1;
                lv_buttonmatrix_set_button_width(obj, i++, (uint32_t)(w < 1 ? 1 : w > 15 ? 15 : w));
            }
        }
    }
}

static void buttonmatrix_describe(lv_obj_t *obj, cJSON *out)
{
    uint32_t n = btnm_count(obj);
    cJSON_AddNumberToObject(out, "buttons", n);
    cJSON *checked = cJSON_AddArrayToObject(out, "checked_buttons");
    for (uint32_t i = 0; i < n; i++) {
        if (lv_buttonmatrix_has_button_ctrl(obj, i, LV_BUTTONMATRIX_CTRL_CHECKED)) {
            cJSON_AddItemToArray(checked, cJSON_CreateNumber(i));
        }
    }
}

static const char *const BTNM_PROPS[] = {"map", "ctrl", "widths", "one_checked", NULL};
#endif

/* ---- checkbox / switch -------------------------------------------------- */

#if LV_USE_CHECKBOX
static lv_obj_t *checkbox_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_checkbox_create(parent);
    lv_checkbox_set_text(o, "");
    return o;
}

static void cb_text(lv_obj_t *obj, const char *s)
{
    lv_checkbox_set_text(obj, s);
}

static void checkbox_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const char *s;
    if ((s = ue_get_str(node, "text", ctx))) {
        ue_set_text(obj, s, cb_text);
    }
}

static void checkbox_describe(lv_obj_t *obj, cJSON *out)
{
    cJSON_AddStringToObject(out, "text", lv_checkbox_get_text(obj));
}

static const char *const CHECKBOX_PROPS[] = {"text", NULL};
#endif

#if LV_USE_SWITCH
static lv_obj_t *switch_create(lv_obj_t *parent)
{
    return lv_switch_create(parent);
}
#endif

/* ---- Registry ----------------------------------------------------------- */

static const ue_widget_t WIDGETS[] = {
    {"container", "Invisible layout box (no style, sizes to content). Use for rows/columns.",
     container_create, NULL, NULL, NO_PROPS},
    {"obj", "Themed panel/card (border, padding, background).", obj_create, NULL, NULL,
     NO_PROPS},
    {"label", "Text. 'text' supports {symbol} names; long_mode: wrap|dots|scroll|scroll_circular|clip.",
     label_create, label_apply, label_describe, LABEL_PROPS},
#if LV_USE_SPAN
    {"span", "Rich text: spans [{text,color,font_size,decor,opa,letter_space}]; mode fixed|expand|break.",
     span_create, span_apply, span_describe, SPAN_PROPS},
#endif
#if LV_USE_TEXTAREA
    {"textarea", "Editable text box; pair with a keyboard widget for typing.", textarea_create,
     textarea_apply, textarea_describe, TEXTAREA_PROPS, .call = textarea_call,
     .methods = TEXTAREA_METHODS},
#endif
#if LV_USE_ARCLABEL
    {"arclabel", "Text along an arc: radius, angle_start, angle_size (degrees), dir.",
     arclabel_create, arclabel_apply, NULL, ARCLABEL_PROPS},
#endif
    {"button", "Push button with a centered label 'text'; set checkable for toggle.",
     button_create, button_apply, button_describe, BUTTON_PROPS},
#if LV_USE_BUTTONMATRIX
    {"buttonmatrix", "Grid of buttons: map [labels, \"\\n\" = new row], ctrl [[flags]...], widths [1-15], one_checked.",
     buttonmatrix_create, buttonmatrix_apply, buttonmatrix_describe, BTNM_PROPS},
#endif
#if LV_USE_CHECKBOX
    {"checkbox", "Checkbox with 'text'; use 'checked' to set state.", checkbox_create,
     checkbox_apply, checkbox_describe, CHECKBOX_PROPS},
#endif
#if LV_USE_SWITCH
    {"switch", "Toggle switch; use 'checked' to set state.", switch_create, NULL, NULL, NO_PROPS},
#endif
};

size_t ue_widgets_basic(const ue_widget_t **out)
{
    *out = WIDGETS;
    return sizeof(WIDGETS) / sizeof(WIDGETS[0]);
}
