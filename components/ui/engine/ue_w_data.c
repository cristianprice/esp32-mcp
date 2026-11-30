/**
 * @file ue_w_data.c
 * @brief Data widgets for the UI engine: chart, table.
 */
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "ue_internal.h"

static const char *TAG = "ue_data";

/* ---- chart -------------------------------------------------------------- */

#if LV_USE_CHART
#define CHART_MAX_POINTS 1000
#define CHART_MAX_SERIES 8

static const ue_enum_t CHART_TYPES[] = {
    {"line", LV_CHART_TYPE_LINE}, {"bar", LV_CHART_TYPE_BAR},
    {"stacked", LV_CHART_TYPE_STACKED}, {"scatter", LV_CHART_TYPE_SCATTER},
    {"none", LV_CHART_TYPE_NONE}, {NULL, 0},
};
static const ue_enum_t CHART_UPDATE[] = {
    {"shift", LV_CHART_UPDATE_MODE_SHIFT}, {"circular", LV_CHART_UPDATE_MODE_CIRCULAR},
    {NULL, 0},
};

static lv_obj_t *chart_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_chart_create(parent);
    lv_obj_set_size(o, lv_pct(100), 160);
    return o;
}

static lv_chart_series_t *series_at(lv_obj_t *obj, int idx)
{
    lv_chart_series_t *s = lv_chart_get_series_next(obj, NULL);
    for (int i = 0; s && i < idx; i++) {
        s = lv_chart_get_series_next(obj, s);
    }
    return s;
}

static int series_count(lv_obj_t *obj)
{
    int n = 0;
    for (lv_chart_series_t *s = lv_chart_get_series_next(obj, NULL); s;
         s = lv_chart_get_series_next(obj, s)) {
        n++;
    }
    return n;
}

/**
 * Loads @p pts into @p ser from the first point. Numbers set y; for scatter charts
 * [x, y] pairs set both. Remaining points become "none" (gaps).
 */
static void load_points(lv_obj_t *obj, lv_chart_series_t *ser, const cJSON *pts, ue_ctx_t *ctx)
{
    uint32_t cnt = lv_chart_get_point_count(obj);
    bool scatter = lv_chart_get_type(obj) == LV_CHART_TYPE_SCATTER;
    lv_chart_set_all_values(obj, ser, LV_CHART_POINT_NONE);
    int32_t *ys = lv_chart_get_series_y_array(obj, ser);
    int32_t *xs = scatter ? lv_chart_get_series_x_array(obj, ser) : NULL;
    uint32_t i = 0;
    bool warned = false;
    const cJSON *p;
    cJSON_ArrayForEach(p, pts) {
        if (i >= cnt) {
            ue_warn(ctx, "more points than point_count %lu (extra ignored)", (unsigned long)cnt);
            break;
        }
        if (cJSON_IsNumber(p)) {
            ys[i] = (int32_t)p->valuedouble;
            if (xs) {
                xs[i] = (int32_t)i;
            }
        } else if (xs && cJSON_IsArray(p) && cJSON_GetArraySize(p) == 2 &&
                   cJSON_IsNumber(cJSON_GetArrayItem(p, 0)) &&
                   cJSON_IsNumber(cJSON_GetArrayItem(p, 1))) {
            xs[i] = (int32_t)cJSON_GetArrayItem(p, 0)->valuedouble;
            ys[i] = (int32_t)cJSON_GetArrayItem(p, 1)->valuedouble;
        } else if (!cJSON_IsNull(p) && !warned) {
            ue_warn(ctx, "points must be numbers%s (null = gap)", xs ? " or [x, y]" : "");
            warned = true;
        }
        i++;
    }
    /* add_point continues after the loaded points (in shift mode they end up right-aligned). */
    lv_chart_set_x_start_point(obj, ser, cnt ? i % cnt : 0);
    lv_chart_refresh(obj);
}

static void chart_set_series(lv_obj_t *obj, const cJSON *arr, ue_ctx_t *ctx)
{
    if (!cJSON_IsArray(arr)) {
        ue_warn(ctx, "'series' must be an array of {color, points, axis}");
        return;
    }
    lv_chart_series_t *s;
    while ((s = lv_chart_get_series_next(obj, NULL))) {
        lv_chart_remove_series(obj, s);
    }
    static const lv_palette_t PAL[] = {LV_PALETTE_ORANGE, LV_PALETTE_CYAN, LV_PALETTE_LIME,
                                       LV_PALETTE_PINK, LV_PALETTE_YELLOW, LV_PALETTE_PURPLE};
    int i = 0;
    const cJSON *it;
    cJSON_ArrayForEach(it, arr) {
        if (i >= CHART_MAX_SERIES) {
            ue_warn(ctx, "at most %d series (extra ignored)", CHART_MAX_SERIES);
            break;
        }
        lv_color_t c = lv_palette_main(PAL[i % (sizeof(PAL) / sizeof(PAL[0]))]);
        const cJSON *cj = ue_get(it, "color");
        if (cj && !ue_parse_color(cj, &c)) {
            ue_warn(ctx, "series[%d].color: invalid color", i);
        }
        const char *axis = cJSON_GetStringValue(ue_get(it, "axis"));
        lv_chart_axis_t ax = (axis && strcmp(axis, "secondary") == 0)
                                 ? LV_CHART_AXIS_SECONDARY_Y
                                 : LV_CHART_AXIS_PRIMARY_Y;
        lv_chart_series_t *ser = lv_chart_add_series(obj, c, ax);
        if (!ser) {
            ue_warn(ctx, "series[%d]: out of memory", i);
            break;
        }
        const cJSON *pts = ue_get(it, "points");
        if (pts) {
            load_points(obj, ser, pts, ctx);
        }
        i++;
    }
    ESP_LOGD(TAG, "chart: %d series", i);
}

/** Largest "points" array among the series (0 if none). */
static int longest_series(const cJSON *arr)
{
    int n = 0;
    const cJSON *it;
    cJSON_ArrayForEach(it, (cJSON_IsArray(arr) ? arr : NULL)) {
        int k = cJSON_GetArraySize(ue_get(it, "points"));
        n = k > n ? k : n;
    }
    return n;
}

static void range_of(const cJSON *node, const char *key, lv_obj_t *obj, lv_chart_axis_t axis,
                     ue_ctx_t *ctx)
{
    const cJSON *j = ue_get(node, key);
    if (!j) {
        return;
    }
    if (!cJSON_IsArray(j) || cJSON_GetArraySize(j) != 2 ||
        !cJSON_IsNumber(cJSON_GetArrayItem(j, 0)) || !cJSON_IsNumber(cJSON_GetArrayItem(j, 1))) {
        ue_warn(ctx, "'%s' must be [min, max]", key);
        return;
    }
    lv_chart_set_axis_range(obj, axis, (int32_t)cJSON_GetArrayItem(j, 0)->valuedouble,
                            (int32_t)cJSON_GetArrayItem(j, 1)->valuedouble);
}

static void chart_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *j;
    int e;
    int32_t v = 0;
    if ((j = ue_get(node, "chart_type")) && ue_enum(j, CHART_TYPES, &e, ctx, "chart_type")) {
        lv_chart_set_type(obj, (lv_chart_type_t)e);
    }
    if ((j = ue_get(node, "update_mode")) && ue_enum(j, CHART_UPDATE, &e, ctx, "update_mode")) {
        lv_chart_set_update_mode(obj, (lv_chart_update_mode_t)e);
    }
    const cJSON *series = ue_get(node, "series");
    if (!ue_get_int(node, "point_count", &v, ctx) && series) {
        v = longest_series(series);
        if (v == (int32_t)lv_chart_get_point_count(obj)) {
            v = 0;  /* unchanged */
        }
    }
    if (v > 0 || ue_get(node, "point_count")) {
        if (v < 1 || v > CHART_MAX_POINTS) {
            ue_warn(ctx, "'point_count' must be 1..%d", CHART_MAX_POINTS);
        } else {
            lv_chart_set_point_count(obj, (uint32_t)v);
        }
    }
    range_of(node, "y_range", obj, LV_CHART_AXIS_PRIMARY_Y, ctx);
    range_of(node, "y2_range", obj, LV_CHART_AXIS_SECONDARY_Y, ctx);
    range_of(node, "x_range", obj, LV_CHART_AXIS_PRIMARY_X, ctx);
    if ((j = ue_get(node, "div_lines"))) {
        if (cJSON_IsArray(j) && cJSON_GetArraySize(j) == 2) {
            lv_chart_set_div_line_count(obj, (uint32_t)cJSON_GetArrayItem(j, 0)->valueint,
                                        (uint32_t)cJSON_GetArrayItem(j, 1)->valueint);
        } else {
            ue_warn(ctx, "'div_lines' must be [horizontal, vertical]");
        }
    }
    if (series) {
        chart_set_series(obj, series, ctx);
    }
}

static void chart_describe(lv_obj_t *obj, cJSON *out)
{
    cJSON_AddNumberToObject(out, "point_count", lv_chart_get_point_count(obj));
    cJSON_AddNumberToObject(out, "series", series_count(obj));
}

static lv_chart_series_t *call_series(lv_obj_t *obj, const cJSON *args, ue_ctx_t *ctx)
{
    int32_t idx = 0;
    ue_get_int(args, "series", &idx, ctx);
    lv_chart_series_t *s = series_at(obj, idx);
    if (!s) {
        ue_fail(ctx, "no series %ld (chart has %d)", (long)idx, series_count(obj));
    }
    return s;
}

static bool chart_call(lv_obj_t *obj, const char *method, const cJSON *args, cJSON *out,
                       ue_ctx_t *ctx)
{
    (void)out;
    if (strcmp(method, "add_point") == 0) {
        lv_chart_series_t *s = call_series(obj, args, ctx);
        const cJSON *val = ue_get(args, "value");
        const cJSON *vals = ue_get(args, "values");
        if (!s) {
            return true;
        }
        if (cJSON_IsNumber(val)) {
            lv_chart_set_next_value(obj, s, (int32_t)val->valuedouble);
        } else if (cJSON_IsArray(vals)) {
            const cJSON *it;
            cJSON_ArrayForEach(it, vals) {
                lv_chart_set_next_value(obj, s, cJSON_IsNumber(it) ? (int32_t)it->valuedouble
                                                                   : LV_CHART_POINT_NONE);
            }
        } else {
            ue_fail(ctx, "add_point needs 'value' (number) or 'values' (array)");
            return true;
        }
        lv_chart_refresh(obj);
    } else if (strcmp(method, "set_points") == 0) {
        lv_chart_series_t *s = call_series(obj, args, ctx);
        const cJSON *pts = ue_get(args, "points");
        if (s && !cJSON_IsArray(pts)) {
            ue_fail(ctx, "set_points needs 'points' (array)");
        } else if (s) {
            load_points(obj, s, pts, ctx);
        }
    } else if (strcmp(method, "refresh") == 0) {
        lv_chart_refresh(obj);
    } else {
        return false;
    }
    return true;
}

static const char *const CHART_PROPS[] = {"chart_type", "series", "point_count", "y_range",
                                          "y2_range", "x_range", "div_lines", "update_mode",
                                          NULL};
static const char *const CHART_METHODS[] = {
    "add_point(series=0, value | values[]) - append (shifts/wraps per update_mode)",
    "set_points(series=0, points[])", "refresh()", NULL};
#endif

/* ---- table -------------------------------------------------------------- */

#if LV_USE_TABLE
#define TABLE_MAX_CELLS 400

static lv_obj_t *table_create(lv_obj_t *parent)
{
    return lv_table_create(parent);
}

static void table_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *rows = ue_get(node, "rows");
    if (rows) {
        int nr = cJSON_IsArray(rows) ? cJSON_GetArraySize(rows) : -1;
        int nc = 0;
        const cJSON *r;
        cJSON_ArrayForEach(r, (nr > 0 ? rows : NULL)) {
            int k = cJSON_GetArraySize(r);
            nc = k > nc ? k : nc;
        }
        if (nr < 0) {
            ue_warn(ctx, "'rows' must be an array of arrays of strings/numbers");
        } else if ((long)nr * nc > TABLE_MAX_CELLS) {
            ue_warn(ctx, "'rows': at most %d cells", TABLE_MAX_CELLS);
        } else {
            lv_table_set_row_count(obj, (uint32_t)nr);
            lv_table_set_column_count(obj, (uint32_t)(nc ? nc : 1));
            uint32_t ri = 0;
            cJSON_ArrayForEach(r, rows) {
                for (int ci = 0; ci < nc; ci++) {
                    const cJSON *c = cJSON_GetArrayItem(r, ci);
                    char num[24];
                    const char *txt = "";
                    if (cJSON_IsString(c)) {
                        txt = c->valuestring;
                    } else if (cJSON_IsNumber(c)) {
                        snprintf(num, sizeof(num), "%g", c->valuedouble);
                        txt = num;
                    }
                    char *t = ue_text_expand(txt);
                    lv_table_set_cell_value(obj, ri, (uint32_t)ci, t ? t : txt);  /* copies */
                    lv_free(t);
                }
                ri++;
            }
        }
    }
    const cJSON *cw = ue_get(node, "col_widths");
    if (cw) {
        if (!cJSON_IsArray(cw)) {
            ue_warn(ctx, "'col_widths' must be an array of pixel widths");
        } else {
            uint32_t ci = 0;
            const cJSON *c;
            cJSON_ArrayForEach(c, cw) {
                if (ci >= lv_table_get_column_count(obj)) {
                    lv_table_set_column_count(obj, ci + 1);
                }
                if (cJSON_IsNumber(c) && c->valueint > 0) {
                    lv_table_set_column_width(obj, ci, c->valueint);
                }
                ci++;
            }
        }
    }
}

static void table_describe(lv_obj_t *obj, cJSON *out)
{
    cJSON_AddNumberToObject(out, "rows", lv_table_get_row_count(obj));
    cJSON_AddNumberToObject(out, "cols", lv_table_get_column_count(obj));
    uint32_t r, c;
    lv_table_get_selected_cell(obj, &r, &c);
    if (r != LV_TABLE_CELL_NONE && c != LV_TABLE_CELL_NONE) {
        cJSON *sel = cJSON_AddArrayToObject(out, "selected");
        cJSON_AddItemToArray(sel, cJSON_CreateNumber(r));
        cJSON_AddItemToArray(sel, cJSON_CreateNumber(c));
    }
}

static const char *const TABLE_PROPS[] = {"rows", "col_widths", NULL};
#endif

/* ---- Registry ----------------------------------------------------------- */

static const ue_widget_t WIDGETS[] = {
#if LV_USE_CHART
    {.type = "chart",
     .desc = "Line/bar/scatter chart: chart_type line|bar|stacked|scatter, series [{color, "
             "points[], axis primary|secondary}] (replaces all series; scatter points may be "
             "[x,y]), point_count (default: longest series), y_range [min,max], y2_range, "
             "x_range (scatter), div_lines [h,v], update_mode shift|circular.",
     .create = chart_create, .apply = chart_apply, .describe = chart_describe,
     .props = CHART_PROPS, .call = chart_call, .methods = CHART_METHODS},
#endif
#if LV_USE_TABLE
    {.type = "table",
     .desc = "Text grid: rows [[cells]] (strings or numbers; replaces all), col_widths [px]. "
             "Size it with w/h; it scrolls.",
     .create = table_create, .apply = table_apply, .describe = table_describe,
     .props = TABLE_PROPS, .no_children = true},
#endif
};

size_t ue_widgets_data(const ue_widget_t **out)
{
    *out = WIDGETS;
    return sizeof(WIDGETS) / sizeof(WIDGETS[0]);
}
