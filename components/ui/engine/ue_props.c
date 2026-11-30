/**
 * @file ue_props.c
 * @brief Common node properties: geometry, flags, states, flex/grid layout.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ue_internal.h"

const char *const UE_COMMON_PROPS[] = {
    "type", "id", "x", "y", "w", "h", "min_w", "max_w", "min_h", "max_h", "align",
    "hidden", "clickable", "scrollable", "scrollbar", "checked", "disabled", "state",
    "layout", "flow", "gap", "flex_align", "cross_align", "track_align", "flex_grow",
    "grid", "cell", "style", "styles", "events", "children", "portrait", "landscape", NULL,
};

bool ue_is_common_prop(const char *key)
{
    for (const char *const *p = UE_COMMON_PROPS; *p; p++) {
        if (strcmp(*p, key) == 0) {
            return true;
        }
    }
    return false;
}

/* ---- JSON helpers ------------------------------------------------------- */

bool ue_get_int(const cJSON *node, const char *key, int32_t *out, ue_ctx_t *ctx)
{
    const cJSON *j = ue_get(node, key);
    if (!j) {
        return false;
    }
    if (!cJSON_IsNumber(j)) {
        ue_warn(ctx, "'%s' must be a number", key);
        return false;
    }
    *out = (int32_t)j->valuedouble;
    return true;
}

bool ue_get_bool(const cJSON *node, const char *key, bool *out, ue_ctx_t *ctx)
{
    const cJSON *j = ue_get(node, key);
    if (!j) {
        return false;
    }
    if (!cJSON_IsBool(j)) {
        ue_warn(ctx, "'%s' must be true or false", key);
        return false;
    }
    *out = cJSON_IsTrue(j);
    return true;
}

const char *ue_get_str(const cJSON *node, const char *key, ue_ctx_t *ctx)
{
    const cJSON *j = ue_get(node, key);
    if (!j) {
        return NULL;
    }
    if (!cJSON_IsString(j)) {
        ue_warn(ctx, "'%s' must be a string", key);
        return NULL;
    }
    return j->valuestring;
}

lv_anim_enable_t ue_get_anim(const cJSON *node, ue_ctx_t *ctx)
{
    bool b = false;
    ue_get_bool(node, "anim", &b, ctx);
    return b ? LV_ANIM_ON : LV_ANIM_OFF;
}

char *ue_join_options(const cJSON *v, ue_ctx_t *ctx, const char *key)
{
    if (cJSON_IsString(v)) {
        char *t = ue_text_expand(v->valuestring);
        return t ? t : lv_strdup(v->valuestring);
    }
    if (!cJSON_IsArray(v)) {
        ue_warn(ctx, "'%s' must be an array of strings", key);
        return NULL;
    }
    size_t len = 1;
    const cJSON *it;
    cJSON_ArrayForEach(it, v) {
        if (!cJSON_IsString(it)) {
            ue_warn(ctx, "'%s' must contain only strings", key);
            return NULL;
        }
        len += strlen(it->valuestring) + 1;
    }
    char *buf = lv_malloc(len);
    if (!buf) {
        ue_warn(ctx, "'%s': out of memory", key);
        return NULL;
    }
    size_t pos = 0;
    cJSON_ArrayForEach(it, v) {
        if (pos) {
            buf[pos++] = '\n';
        }
        size_t l = strlen(it->valuestring);
        memcpy(buf + pos, it->valuestring, l);
        pos += l;
    }
    buf[pos] = '\0';
    char *t = ue_text_expand(buf);
    if (t) {
        lv_free(buf);
        return t;
    }
    return buf;
}

bool ue_enum(const cJSON *v, const ue_enum_t *tbl, int *out, ue_ctx_t *ctx, const char *key)
{
    const char *s = cJSON_GetStringValue(v);
    if (s) {
        for (const ue_enum_t *e = tbl; e->name; e++) {
            if (strcmp(e->name, s) == 0) {
                *out = e->value;
                return true;
            }
        }
    }
    char names[200];
    size_t pos = 0;
    names[0] = '\0';
    for (const ue_enum_t *e = tbl; e->name && pos < sizeof(names); e++) {
        pos += snprintf(names + pos, sizeof(names) - pos, "%s%s", pos ? ", " : "", e->name);
    }
    ue_warn(ctx, "'%s': invalid value%s%s%s (one of: %s)", key, s ? " '" : "", s ? s : "",
            s ? "'" : "", names);
    return false;
}

/* ---- Sizes -------------------------------------------------------------- */

bool ue_parse_size(const cJSON *v, int32_t *out)
{
    if (cJSON_IsNumber(v)) {
        *out = (int32_t)v->valuedouble;
        return true;
    }
    const char *s = cJSON_GetStringValue(v);
    if (!s || !s[0]) {
        return false;
    }
    if (strcmp(s, "content") == 0) {
        *out = LV_SIZE_CONTENT;
        return true;
    }
    if (strcmp(s, "fill") == 0) {
        *out = lv_pct(100);
        return true;
    }
    char *end;
    long n = strtol(s, &end, 10);
    if (end == s) {
        return false;
    }
    if (*end == '%' && end[1] == '\0') {
        if (n < -1000 || n > 1000) {
            return false;
        }
        *out = lv_pct((int32_t)n);
        return true;
    }
    if (*end == '\0' || strcmp(end, "px") == 0) {
        *out = (int32_t)n;
        return true;
    }
    return false;
}

bool ue_landscape(void)
{
    lv_display_t *d = lv_display_get_default();
    return lv_display_get_horizontal_resolution(d) > lv_display_get_vertical_resolution(d);
}

/* ---- Enums -------------------------------------------------------------- */

static const ue_enum_t ALIGNS[] = {
    {"default", LV_ALIGN_DEFAULT},     {"top_left", LV_ALIGN_TOP_LEFT},
    {"top_mid", LV_ALIGN_TOP_MID},     {"top_right", LV_ALIGN_TOP_RIGHT},
    {"left_mid", LV_ALIGN_LEFT_MID},   {"center", LV_ALIGN_CENTER},
    {"right_mid", LV_ALIGN_RIGHT_MID}, {"bottom_left", LV_ALIGN_BOTTOM_LEFT},
    {"bottom_mid", LV_ALIGN_BOTTOM_MID}, {"bottom_right", LV_ALIGN_BOTTOM_RIGHT},
    {NULL, 0},
};

#define LAYOUT_NONE -1
#define LAYOUT_GRID -2
static const ue_enum_t LAYOUTS[] = {
    {"none", LAYOUT_NONE},
    {"grid", LAYOUT_GRID},
    {"row", LV_FLEX_FLOW_ROW},
    {"column", LV_FLEX_FLOW_COLUMN},
    {"row_wrap", LV_FLEX_FLOW_ROW_WRAP},
    {"column_wrap", LV_FLEX_FLOW_COLUMN_WRAP},
    {"row_reverse", LV_FLEX_FLOW_ROW_REVERSE},
    {"column_reverse", LV_FLEX_FLOW_COLUMN_REVERSE},
    {"row_wrap_reverse", LV_FLEX_FLOW_ROW_WRAP_REVERSE},
    {"column_wrap_reverse", LV_FLEX_FLOW_COLUMN_WRAP_REVERSE},
    {NULL, 0},
};

static const ue_enum_t FLEX_ALIGNS[] = {
    {"start", LV_FLEX_ALIGN_START},
    {"end", LV_FLEX_ALIGN_END},
    {"center", LV_FLEX_ALIGN_CENTER},
    {"space_between", LV_FLEX_ALIGN_SPACE_BETWEEN},
    {"space_around", LV_FLEX_ALIGN_SPACE_AROUND},
    {"space_evenly", LV_FLEX_ALIGN_SPACE_EVENLY},
    {NULL, 0},
};

static const ue_enum_t GRID_ALIGNS[] = {
    {"start", LV_GRID_ALIGN_START},
    {"center", LV_GRID_ALIGN_CENTER},
    {"end", LV_GRID_ALIGN_END},
    {"stretch", LV_GRID_ALIGN_STRETCH},
    {NULL, 0},
};

static const ue_enum_t SCROLLBARS[] = {
    {"off", LV_SCROLLBAR_MODE_OFF},
    {"on", LV_SCROLLBAR_MODE_ON},
    {"active", LV_SCROLLBAR_MODE_ACTIVE},
    {"auto", LV_SCROLLBAR_MODE_AUTO},
    {NULL, 0},
};

static const ue_enum_t STATES[] = {
    {"checked", LV_STATE_CHECKED},
    {"disabled", LV_STATE_DISABLED},
    {"focused", LV_STATE_FOCUSED},
    {NULL, 0},
};

/* ---- Grid --------------------------------------------------------------- */

static void grid_free(void *p)
{
    lv_free(p);
}

/** Builds an LV_GRID_TEMPLATE_LAST-terminated template from a JSON array. */
static int32_t *grid_template(const cJSON *arr, const char *key, ue_ctx_t *ctx)
{
    int n = cJSON_IsArray(arr) ? cJSON_GetArraySize(arr) : 0;
    if (n == 0) {
        ue_warn(ctx, "grid.%s must be a non-empty array; using [\"content\"]", key);
    }
    int32_t *t = lv_malloc(sizeof(int32_t) * (size_t)(n > 0 ? n + 1 : 2));
    if (!t) {
        return NULL;
    }
    if (n == 0) {
        t[0] = LV_GRID_CONTENT;
        t[1] = LV_GRID_TEMPLATE_LAST;
        return t;
    }
    int i = 0;
    const cJSON *v;
    cJSON_ArrayForEach(v, arr) {
        const char *s = cJSON_GetStringValue(v);
        int32_t val = LV_GRID_CONTENT;
        if (cJSON_IsNumber(v)) {
            val = (int32_t)v->valuedouble;
        } else if (s && strcmp(s, "content") == 0) {
            val = LV_GRID_CONTENT;
        } else if (s) {
            char *end;
            long fr = strtol(s, &end, 10);
            if (end != s && strcmp(end, "fr") == 0 && fr > 0 && fr < 100) {
                val = LV_GRID_FR(fr);
            } else {
                ue_warn(ctx, "grid.%s[%d]: use pixels, \"Nfr\" or \"content\"", key, i);
            }
        }
        t[i++] = val;
    }
    t[i] = LV_GRID_TEMPLATE_LAST;
    return t;
}

static void apply_grid(lv_obj_t *obj, const cJSON *grid, ue_ctx_t *ctx)
{
    if (!cJSON_IsObject(grid)) {
        ue_warn(ctx, "'grid' must be {\"cols\": [...], \"rows\": [...]}");
        return;
    }
    if (!ue_meta(obj)) {
        ue_warn(ctx, "'grid' is not supported on the root; render a container instead");
        return;
    }
    int32_t *cols = grid_template(ue_get(grid, "cols"), "cols", ctx);
    int32_t *rows = grid_template(ue_get(grid, "rows"), "rows", ctx);
    if (!cols || !rows) {
        lv_free(cols);
        lv_free(rows);
        ue_warn(ctx, "out of memory for grid");
        return;
    }
    lv_obj_set_grid_dsc_array(obj, cols, rows);
    lv_obj_set_layout(obj, LV_LAYOUT_GRID);
    /* Owned after LVGL has the new pointers, so the old arrays are no longer used. */
    ue_own(obj, UE_OWN_GRID_COLS, cols, grid_free);
    ue_own(obj, UE_OWN_GRID_ROWS, rows, grid_free);
}

static void apply_cell(lv_obj_t *obj, const cJSON *cell, ue_ctx_t *ctx)
{
    if (!cJSON_IsObject(cell)) {
        ue_warn(ctx, "'cell' must be {\"col\":0,\"row\":0,...}");
        return;
    }
    int32_t col = 0, row = 0, cs = 1, rs = 1;
    ue_get_int(cell, "col", &col, ctx);
    ue_get_int(cell, "row", &row, ctx);
    ue_get_int(cell, "col_span", &cs, ctx);
    ue_get_int(cell, "row_span", &rs, ctx);
    int xa = LV_GRID_ALIGN_STRETCH, ya = LV_GRID_ALIGN_STRETCH;
    if (ue_get(cell, "x_align")) {
        ue_enum(ue_get(cell, "x_align"), GRID_ALIGNS, &xa, ctx, "cell.x_align");
    }
    if (ue_get(cell, "y_align")) {
        ue_enum(ue_get(cell, "y_align"), GRID_ALIGNS, &ya, ctx, "cell.y_align");
    }
    lv_obj_set_grid_cell(obj, xa, col, cs < 1 ? 1 : cs, ya, row, rs < 1 ? 1 : rs);
}

/* ---- Apply -------------------------------------------------------------- */

static void set_flag(lv_obj_t *obj, lv_obj_flag_t f, bool on)
{
    if (on) {
        lv_obj_add_flag(obj, f);
    } else {
        lv_obj_remove_flag(obj, f);
    }
}

static void set_state(lv_obj_t *obj, lv_state_t s, bool on)
{
    if (on) {
        lv_obj_add_state(obj, s);
    } else {
        lv_obj_remove_state(obj, s);
    }
}

static void apply_layout(lv_obj_t *obj, int v)
{
    if (v == LAYOUT_NONE) {
        lv_obj_set_layout(obj, LV_LAYOUT_NONE);
    } else if (v == LAYOUT_GRID) {
        lv_obj_set_layout(obj, LV_LAYOUT_GRID);
    } else {
        lv_obj_set_flex_flow(obj, (lv_flex_flow_t)v);
    }
}

void ue_apply_common(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    static const struct {
        const char *key;
        int which;
    } SIZES[] = {{"x", 0}, {"y", 1}, {"w", 2}, {"h", 3},
                 {"min_w", 4}, {"max_w", 5}, {"min_h", 6}, {"max_h", 7}};
    for (size_t i = 0; i < sizeof(SIZES) / sizeof(SIZES[0]); i++) {
        const cJSON *j = ue_get(node, SIZES[i].key);
        int32_t v;
        if (!j) {
            continue;
        }
        if (!ue_parse_size(j, &v)) {
            ue_warn(ctx, "'%s': use pixels, \"N%%\", \"content\" or \"fill\"", SIZES[i].key);
            continue;
        }
        switch (SIZES[i].which) {
        case 0: lv_obj_set_x(obj, v); break;
        case 1: lv_obj_set_y(obj, v); break;
        case 2: lv_obj_set_width(obj, v); break;
        case 3: lv_obj_set_height(obj, v); break;
        case 4: lv_obj_set_style_min_width(obj, v, 0); break;
        case 5: lv_obj_set_style_max_width(obj, v, 0); break;
        case 6: lv_obj_set_style_min_height(obj, v, 0); break;
        case 7: lv_obj_set_style_max_height(obj, v, 0); break;
        }
    }

    const cJSON *j;
    int e;
    bool b;
    if ((j = ue_get(node, "align")) && ue_enum(j, ALIGNS, &e, ctx, "align")) {
        lv_obj_set_align(obj, (lv_align_t)e);
    }
    if (ue_get_bool(node, "hidden", &b, ctx)) {
        set_flag(obj, LV_OBJ_FLAG_HIDDEN, b);
    }
    if (ue_get_bool(node, "clickable", &b, ctx)) {
        set_flag(obj, LV_OBJ_FLAG_CLICKABLE, b);
    }
    if (ue_get_bool(node, "scrollable", &b, ctx)) {
        set_flag(obj, LV_OBJ_FLAG_SCROLLABLE, b);
    }
    if ((j = ue_get(node, "scrollbar")) && ue_enum(j, SCROLLBARS, &e, ctx, "scrollbar")) {
        lv_obj_set_scrollbar_mode(obj, (lv_scrollbar_mode_t)e);
    }
    if ((j = ue_get(node, "state"))) {
        if (!cJSON_IsArray(j)) {
            ue_warn(ctx, "'state' must be an array, e.g. [\"checked\"]");
        } else {
            lv_obj_remove_state(obj, LV_STATE_CHECKED | LV_STATE_DISABLED | LV_STATE_FOCUSED);
            const cJSON *s;
            cJSON_ArrayForEach(s, j) {
                if (ue_enum(s, STATES, &e, ctx, "state")) {
                    lv_obj_add_state(obj, (lv_state_t)e);
                }
            }
        }
    }
    if (ue_get_bool(node, "checked", &b, ctx)) {
        set_state(obj, LV_STATE_CHECKED, b);
    }
    if (ue_get_bool(node, "disabled", &b, ctx)) {
        set_state(obj, LV_STATE_DISABLED, b);
    }

    if ((j = ue_get(node, "layout")) && ue_enum(j, LAYOUTS, &e, ctx, "layout")) {
        if (ue_meta(obj)) {
            ue_meta(obj)->auto_flow = 0;
        }
        apply_layout(obj, e);
    }
    if ((j = ue_get(node, "flow"))) {
        const char *s = cJSON_GetStringValue(j);
        if (ue_meta(obj)) {
            ue_meta(obj)->auto_flow = s && !strcmp(s, "auto") ? 1 :
                                      s && !strcmp(s, "auto_wrap") ? 2 : 0;
        }
        if (s && strcmp(s, "auto") == 0) {
            lv_obj_set_flex_flow(obj, ue_landscape() ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
        } else if (s && strcmp(s, "auto_wrap") == 0) {
            lv_obj_set_flex_flow(obj, ue_landscape() ? LV_FLEX_FLOW_ROW_WRAP
                                                     : LV_FLEX_FLOW_COLUMN_WRAP);
        } else if (ue_enum(j, LAYOUTS, &e, ctx, "flow")) {
            apply_layout(obj, e);
        }
    }
    int32_t v;
    if (ue_get_int(node, "gap", &v, ctx)) {
        lv_obj_set_style_pad_row(obj, v, 0);
        lv_obj_set_style_pad_column(obj, v, 0);
    }
    if ((j = ue_get(node, "flex_align")) && ue_enum(j, FLEX_ALIGNS, &e, ctx, "flex_align")) {
        lv_obj_set_style_flex_main_place(obj, (lv_flex_align_t)e, 0);
    }
    if ((j = ue_get(node, "cross_align")) && ue_enum(j, FLEX_ALIGNS, &e, ctx, "cross_align")) {
        lv_obj_set_style_flex_cross_place(obj, (lv_flex_align_t)e, 0);
    }
    if ((j = ue_get(node, "track_align")) && ue_enum(j, FLEX_ALIGNS, &e, ctx, "track_align")) {
        lv_obj_set_style_flex_track_place(obj, (lv_flex_align_t)e, 0);
    }
    if (ue_get_int(node, "flex_grow", &v, ctx)) {
        lv_obj_set_flex_grow(obj, (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v));
    }
    if ((j = ue_get(node, "grid"))) {
        if (ue_meta(obj)) {
            ue_meta(obj)->auto_flow = 0;
        }
        apply_grid(obj, j, ctx);
    }
    if ((j = ue_get(node, "cell"))) {
        apply_cell(obj, j, ctx);
    }

    if ((j = ue_get(node, "style"))) {
        if (cJSON_IsObject(j)) {
            ue_apply_style_obj(obj, j, LV_PART_MAIN | LV_STATE_DEFAULT, ctx);
        } else {
            ue_warn(ctx, "'style' must be an object");
        }
    }
    if ((j = ue_get(node, "styles"))) {
        ue_apply_styles(obj, j, ctx);
    }
    ue_events_apply(obj, node, ctx);
}
