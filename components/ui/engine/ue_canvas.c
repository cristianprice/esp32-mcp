#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ue_gfx.h"

#define MAX_OPS 1024
#define MAX_POINTS 256
#define COORD_LIMIT 32767

static const char *arg_string(const cJSON *args, const char *key, const char *def)
{
    const char *value = cJSON_GetStringValue(ue_get(args, key));
    return value ? value : def;
}

static lv_color_t color_arg(const cJSON *args, const char *key, uint32_t def, ue_ctx_t *ctx)
{
    lv_color_t color = lv_color_hex(def);
    const cJSON *j = ue_get(args, key);
    if (j && ((cJSON_IsNumber(j) && (!isfinite(j->valuedouble) || j->valuedouble < 0 ||
                                   j->valuedouble > 0xffffff)) || !ue_parse_color(j, &color))) {
        ue_fail(ctx, "'%s' must be a color (#RRGGBB, name or 0xRRGGBB integer)", key);
    }
    return color;
}

static lv_opa_t opacity(const cJSON *args, ue_ctx_t *ctx)
{
    lv_opa_t opa = LV_OPA_COVER;
    if (ue_get(args, "opa") && !ue_parse_opa(ue_get(args, "opa"), &opa)) {
        ue_fail(ctx, "'opa' must be 0..255 or a percentage");
    }
    return opa;
}

static int coordinate(const cJSON *j, double def, int span, bool normalized, ue_ctx_t *ctx)
{
    double value = j ? (cJSON_IsNumber(j) ? j->valuedouble : NAN) : def;
    if (normalized) {
        value *= span;
    }
    if (!isfinite(value) || value < -COORD_LIMIT || value > COORD_LIMIT) {
        ue_fail(ctx, "coordinates must be finite numbers within +/-32767 pixels");
        return 0;
    }
    return (int)lround(value);
}

static int coord_arg(const cJSON *op, const char *key, double def, int span, bool norm,
                      ue_ctx_t *ctx)
{
    return coordinate(ue_get(op, key), def, span, norm, ctx);
}

static bool point(const cJSON *p, lv_point_t *out, int w, int h, bool norm, ue_ctx_t *ctx)
{
    const cJSON *x = cJSON_IsArray(p) ? cJSON_GetArrayItem(p, 0) : ue_get(p, "x");
    const cJSON *y = cJSON_IsArray(p) ? cJSON_GetArrayItem(p, 1) : ue_get(p, "y");
    if (!x || !y) {
        ue_fail(ctx, "points must be [x,y] pairs or {x,y} objects");
        return false;
    }
    out->x = coordinate(x, 0, w - 1, norm, ctx);
    out->y = coordinate(y, 0, h - 1, norm, ctx);
    return !ctx->failed;
}

static bool gradient(const cJSON *spec, lv_grad_dsc_t *grad, ue_ctx_t *ctx)
{
    if (!spec) {
        return true;
    }
    const cJSON *stops = ue_get(spec, "stops");
    int n = cJSON_GetArraySize(stops);
    if (!cJSON_IsArray(stops) || n < 2 || n > LV_GRADIENT_MAX_STOPS) {
        ue_fail(ctx, "gradient.stops needs 2..%d {color,pos?,opa?} entries",
                LV_GRADIENT_MAX_STOPS);
        return false;
    }
    lv_color_t colors[LV_GRADIENT_MAX_STOPS] = {0};
    lv_opa_t opas[LV_GRADIENT_MAX_STOPS] = {0};
    uint8_t positions[LV_GRADIENT_MAX_STOPS] = {0};
    int i = 0;
    const cJSON *stop;
    cJSON_ArrayForEach(stop, stops) {
        if (cJSON_IsObject(stop)) {
            colors[i] = color_arg(stop, "color", 0xffffff, ctx);
            opas[i] = opacity(stop, ctx);
            positions[i] = ue_gfx_int(stop, "pos", i * 255 / (n - 1), 0, 255, ctx);
        } else if (ue_parse_color(stop, &colors[i])) {
            opas[i] = 255;
            positions[i] = i * 255 / (n - 1);
        } else {
            ue_fail(ctx, "invalid gradient stop");
        }
        if (i && positions[i] < positions[i - 1]) {
            ue_fail(ctx, "gradient stop positions must be nondecreasing");
        }
        i++;
    }
    const char *type = arg_string(spec, "type", "vertical");
    lv_grad_extend_t extend = LV_GRAD_EXTEND_PAD;
    const char *mode = arg_string(spec, "extend", "pad");
    if (!strcmp(mode, "repeat")) {
        extend = LV_GRAD_EXTEND_REPEAT;
    } else if (!strcmp(mode, "reflect")) {
        extend = LV_GRAD_EXTEND_REFLECT;
    } else if (strcmp(mode, "pad")) {
        ue_fail(ctx, "gradient.extend must be pad, repeat or reflect");
    }
    if (ctx->failed) {
        return false;
    }
    lv_grad_init_stops(grad, colors, opas, positions, n);
    if (!strcmp(type, "horizontal")) {
        lv_grad_horizontal_init(grad);
    } else if (!strcmp(type, "vertical")) {
        lv_grad_vertical_init(grad);
    } else if (!strcmp(type, "linear")) {
        int x1 = ue_gfx_int(spec, "x1", 0, -COORD_LIMIT, COORD_LIMIT, ctx);
        int y1 = ue_gfx_int(spec, "y1", 0, -COORD_LIMIT, COORD_LIMIT, ctx);
        int x2 = ue_gfx_int(spec, "x2", 100, -COORD_LIMIT, COORD_LIMIT, ctx);
        int y2 = ue_gfx_int(spec, "y2", 100, -COORD_LIMIT, COORD_LIMIT, ctx);
        if (x1 == x2 && y1 == y2) {
            ue_fail(ctx, "linear gradient endpoints must differ");
        } else {
            lv_grad_linear_init(grad, x1, y1, x2, y2, extend);
        }
    } else if (!strcmp(type, "radial")) {
        int cx = ue_gfx_int(spec, "cx", 50, -COORD_LIMIT, COORD_LIMIT, ctx);
        int cy = ue_gfx_int(spec, "cy", 50, -COORD_LIMIT, COORD_LIMIT, ctx);
        int radius = ue_gfx_int(spec, "r", 50, 1, 4096, ctx);
        lv_grad_radial_init(grad, cx, cy, cx + radius, cy, extend);
    } else if (!strcmp(type, "conical")) {
        int cx = ue_gfx_int(spec, "cx", 50, -COORD_LIMIT, COORD_LIMIT, ctx);
        int cy = ue_gfx_int(spec, "cy", 50, -COORD_LIMIT, COORD_LIMIT, ctx);
        int start = ue_gfx_int(spec, "start", 0, -360, 360, ctx);
        int end = ue_gfx_int(spec, "end", 360, -360, 360, ctx);
        if (start == end) {
            ue_fail(ctx, "conical gradient angles must differ");
        } else {
            lv_grad_conical_init(grad, cx, cy, start, end, extend);
        }
    } else {
        ue_fail(ctx, "unknown gradient type '%s'", type);
    }
    return !ctx->failed;
}

static void draw_line(lv_layer_t *layer, lv_point_t a, lv_point_t b,
                       const lv_draw_line_dsc_t *base)
{
    lv_draw_line_dsc_t dsc = *base;
    dsc.p1 = (lv_point_precise_t){a.x, a.y};
    dsc.p2 = (lv_point_precise_t){b.x, b.y};
    lv_draw_line(layer, &dsc);
}

static int int_compare(const void *a, const void *b)
{
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
}

static void polygon(lv_layer_t *layer, const lv_point_t *points, int n, int height,
                     bool fill, lv_color_t color, lv_opa_t opa,
                     const lv_draw_line_dsc_t *border)
{
    if (fill) {
        int min_y = height - 1, max_y = 0;
        for (int i = 0; i < n; i++) {
            min_y = LV_MIN(min_y, points[i].y);
            max_y = LV_MAX(max_y, points[i].y);
        }
        min_y = LV_MAX(0, min_y);
        max_y = LV_MIN(height - 1, max_y);
        lv_draw_line_dsc_t line;
        lv_draw_line_dsc_init(&line);
        line.color = color;
        line.opa = opa;
        line.width = 1;
        int intersections[MAX_POINTS];
        for (int y = min_y; y <= max_y; y++) {
            int count = 0;
            for (int i = 0, j = n - 1; i < n; j = i++) {
                lv_point_t a = points[j], b = points[i];
                if ((a.y <= y && b.y > y) || (b.y <= y && a.y > y)) {
                    intersections[count++] = a.x +
                        (int)((int64_t)(y - a.y) * (b.x - a.x) / (b.y - a.y));
                }
            }
            qsort(intersections, count, sizeof(intersections[0]), int_compare);
            for (int i = 0; i + 1 < count; i += 2) {
                draw_line(layer, (lv_point_t){intersections[i], y},
                          (lv_point_t){intersections[i + 1], y}, &line);
            }
        }
    }
    if (border->width) {
        for (int i = 0; i < n; i++) {
            draw_line(layer, points[i], points[(i + 1) % n], border);
        }
    }
}

static void put_pixel(lv_draw_buf_t *buf, int x, int y, lv_color_t color, unsigned alpha)
{
    if (x < 0 || y < 0 || x >= buf->header.w || y >= buf->header.h || !alpha) {
        return;
    }
    uint8_t *row = buf->data + y * buf->header.stride;
    unsigned dr, dg, db, da = 255;
    if (buf->header.cf == LV_COLOR_FORMAT_RGB565) {
        uint16_t old = ((uint16_t *)row)[x];
        dr = (old >> 11) * 255 / 31;
        dg = ((old >> 5) & 63) * 255 / 63;
        db = (old & 31) * 255 / 31;
    } else {
        uint8_t *p = row + x * 4;
        db = p[0]; dg = p[1]; dr = p[2]; da = p[3];
    }
    unsigned back = da * (255 - alpha) / 255;
    unsigned a = alpha + back;
    unsigned r = (color.red * alpha + dr * back) / a;
    unsigned g = (color.green * alpha + dg * back) / a;
    unsigned b = (color.blue * alpha + db * back) / a;
    if (buf->header.cf == LV_COLOR_FORMAT_RGB565) {
        ((uint16_t *)row)[x] = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
    } else {
        uint8_t *p = row + x * 4;
        p[0] = b; p[1] = g; p[2] = r; p[3] = a;
    }
}

static void draw_op(lv_obj_t *canvas, const cJSON *op, bool default_norm, ue_ctx_t *ctx)
{
    const char *kind = arg_string(op, "op", "");
    lv_draw_buf_t *buf = lv_canvas_get_draw_buf(canvas);
    int w = buf->header.w, h = buf->header.h;
    bool norm = ue_get(op, "normalized") ? cJSON_IsTrue(ue_get(op, "normalized")) : default_norm;
    int x = coord_arg(op, "x", 0, w - 1, norm, ctx);
    int y = coord_arg(op, "y", 0, h - 1, norm, ctx);
    bool transparent = !strcmp(arg_string(op, "color", ""), "transparent");
    lv_color_t color = transparent ? lv_color_black() : color_arg(op, "color", 0xffffff, ctx);
    lv_opa_t opa = opacity(op, ctx);
    if (ctx->failed) {
        return;
    }
    if (!strcmp(kind, "clear") || !strcmp(kind, "fill")) {
        if (transparent) {
            opa = 0;
        }
        lv_canvas_fill_bg(canvas, color, opa);
        return;
    }
    if (!strcmp(kind, "pixel")) {
        put_pixel(buf, x, y, color, opa);
        return;
    }
    lv_layer_t layer;
    lv_canvas_init_layer(canvas, &layer);
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = color;
    line.opa = opa;
    line.width = ue_gfx_int(op, "width", 2, 1, 512, ctx);
    line.round_start = line.round_end = !cJSON_IsFalse(ue_get(op, "rounded"));
    ue_gfx_image_t *image = NULL;
    if (!strcmp(kind, "rect") || !strcmp(kind, "circle")) {
        bool circle = !strcmp(kind, "circle");
        int r = coord_arg(op, "r", norm ? 0.1 : 10, LV_MIN(w, h), norm, ctx);
        int rw = circle ? r * 2 : coord_arg(op, "w", norm ? 1 : w, w, norm, ctx);
        int rh = circle ? r * 2 : coord_arg(op, "h", norm ? 1 : h, h, norm, ctx);
        if (rw < 1 || rh < 1) {
            ue_fail(ctx, "shape dimensions must be positive");
        }
        lv_draw_rect_dsc_t dsc;
        lv_draw_rect_dsc_init(&dsc);
        dsc.bg_color = color;
        dsc.bg_opa = cJSON_IsFalse(ue_get(op, "fill")) ? 0 : opa;
        dsc.radius = circle ? LV_RADIUS_CIRCLE : ue_gfx_int(op, "radius", 0, 0, 4096, ctx);
        dsc.border_width = ue_gfx_int(op, "border_width", dsc.bg_opa ? 0 : 2, 0, 512, ctx);
        dsc.border_color = ue_get(op, "border_color") ? color_arg(op, "border_color", 0, ctx) : color;
        dsc.border_opa = opa;
        gradient(ue_get(op, "gradient"), &dsc.bg_grad, ctx);
        lv_area_t area = {circle ? x - r : x, circle ? y - r : y,
                          (circle ? x - r : x) + rw - 1,
                          (circle ? y - r : y) + rh - 1};
        if (!ctx->failed) {
            lv_draw_rect(&layer, &dsc, &area);
        }
    } else if (!strcmp(kind, "line")) {
        lv_point_t a = {x, y};
        lv_point_t b = {
            coord_arg(op, "x2", norm ? 1 : w - 1, w - 1, norm, ctx),
            coord_arg(op, "y2", norm ? 1 : h - 1, h - 1, norm, ctx),
        };
        if (!ctx->failed) {
            draw_line(&layer, a, b, &line);
        }
    } else if (!strcmp(kind, "arc")) {
        lv_draw_arc_dsc_t dsc;
        lv_draw_arc_dsc_init(&dsc);
        int radius = coord_arg(op, "r", norm ? 0.1 : 20, LV_MIN(w, h), norm, ctx);
        if (radius < 1 || radius > 4096) {
            ue_fail(ctx, "arc radius must be 1..4096 pixels");
        }
        dsc.center = (lv_point_t){x, y};
        dsc.radius = radius;
        dsc.start_angle = ue_gfx_int(op, "start", 0, 0, 360, ctx);
        dsc.end_angle = ue_gfx_int(op, "end", 270, 0, 360, ctx);
        dsc.width = LV_MIN(line.width, radius);
        dsc.rounded = line.round_start;
        dsc.color = color;
        dsc.opa = opa;
        if (!ctx->failed) {
            lv_draw_arc(&layer, &dsc);
        }
    } else if (!strcmp(kind, "text")) {
        const char *text = cJSON_GetStringValue(ue_get(op, "text"));
        lv_draw_label_dsc_t dsc;
        lv_draw_label_dsc_init(&dsc);
        char *expanded = text ? ue_text_expand(text) : NULL;
        dsc.text = expanded ? expanded : text;
        dsc.text_local = 1;
        dsc.color = color;
        dsc.opa = opa;
        dsc.font = ue_font_nearest(ue_gfx_int(op, "font_size", 20, 1, 256, ctx));
        const char *align = arg_string(op, "align", "left");
        dsc.align = !strcmp(align, "center") ? LV_TEXT_ALIGN_CENTER :
                    !strcmp(align, "right") ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_LEFT;
        int tw = coord_arg(op, "w", norm ? 1 : w, w, norm, ctx);
        int th = coord_arg(op, "h", norm ? 1 : h, h, norm, ctx);
        if (!text || tw < 1 || th < 1) {
            ue_fail(ctx, "text requires a string and positive w/h");
        }
        lv_area_t area = {x, y, x + tw - 1, y + th - 1};
        if (!ctx->failed) {
            lv_draw_label(&layer, &dsc, &area);
        }
        lv_free(expanded);
    } else if (!strcmp(kind, "image")) {
        image = ue_gfx_source(op, ctx);
        if (image) {
            int iw = image->draw.header.w, ih = image->draw.header.h;
            int dw = coord_arg(op, "w", norm ? (double)iw / w : iw, w, norm, ctx);
            int dh = coord_arg(op, "h", norm ? (double)ih / h : ih, h, norm, ctx);
            if (dw < 1 || dh < 1 || dw > 8192 || dh > 8192) {
                ue_fail(ctx, "image dimensions must be 1..8192 pixels");
            }
            lv_draw_image_dsc_t dsc;
            lv_draw_image_dsc_init(&dsc);
            dsc.src = &image->draw;
            dsc.opa = opa;
            dsc.pivot = (lv_point_t){iw / 2, ih / 2};
            dsc.scale_x = (int64_t)dw * 256 / iw;
            dsc.scale_y = (int64_t)dh * 256 / ih;
            dsc.rotation = ue_gfx_int(op, "angle", 0, -3600, 3600, ctx);
            lv_area_t area = {x + (dw - iw) / 2, y + (dh - ih) / 2, 0, 0};
            area.x2 = area.x1 + iw - 1;
            area.y2 = area.y1 + ih - 1;
            if (!ctx->failed) {
                lv_draw_image(&layer, &dsc, &area);
            }
        }
    } else if (!strcmp(kind, "polyline") || !strcmp(kind, "polygon") ||
               !strcmp(kind, "triangle") || !strcmp(kind, "ellipse") ||
               !strcmp(kind, "bezier")) {
        lv_point_t points[MAX_POINTS];
        int n = 0;
        const cJSON *items = ue_get(op, "points");
        if (!strcmp(kind, "ellipse")) {
            int rx = coord_arg(op, "rx", norm ? 0.1 : 20, w, norm, ctx);
            int ry = coord_arg(op, "ry", norm ? 0.1 : 10, h, norm, ctx);
            if (rx < 1 || ry < 1) {
                ue_fail(ctx, "ellipse radii must be positive");
            }
            n = 64;
            for (int i = 0; i < n; i++) {
                double angle = i * 6.283185307179586 / n;
                points[i] = (lv_point_t){x + lround(rx * cos(angle)),
                                          y + lround(ry * sin(angle))};
            }
        } else {
            n = cJSON_GetArraySize(items);
            if (!cJSON_IsArray(items) || n < 2 || n > MAX_POINTS ||
                (!strcmp(kind, "triangle") && n != 3) ||
                (!strcmp(kind, "bezier") && n != 4) ||
                (!strcmp(kind, "polygon") && n < 3)) {
                ue_fail(ctx, "invalid points: 2..256 required; triangle=3, bezier=4, polygon>=3");
            } else {
                int i = 0;
                const cJSON *p;
                cJSON_ArrayForEach(p, items) {
                    if (!point(p, &points[i++], w, h, norm, ctx)) {
                        break;
                    }
                }
            }
        }
        if (!ctx->failed) {
            if (!strcmp(kind, "bezier")) {
                lv_point_t last = points[0];
                for (int i = 1; i <= 64; i++) {
                    double t = (double)i / 64, s = 1 - t;
                    lv_point_t p = {
                        lround(s*s*s*points[0].x + 3*s*s*t*points[1].x +
                               3*s*t*t*points[2].x + t*t*t*points[3].x),
                        lround(s*s*s*points[0].y + 3*s*s*t*points[1].y +
                               3*s*t*t*points[2].y + t*t*t*points[3].y),
                    };
                    draw_line(&layer, last, p, &line);
                    last = p;
                }
            } else if (!strcmp(kind, "polyline")) {
                for (int i = 1; i < n; i++) {
                    draw_line(&layer, points[i - 1], points[i], &line);
                }
            } else {
                bool fill = !cJSON_IsFalse(ue_get(op, "fill"));
                line.width = ue_gfx_int(op, "border_width", fill ? 0 : line.width, 0, 512, ctx);
                line.color = ue_get(op, "border_color") ?
                              color_arg(op, "border_color", 0, ctx) : color;
                if (!ctx->failed) {
                    polygon(&layer, points, n, h, fill, color, opa, &line);
                }
            }
        }
    } else {
        ue_fail(ctx, "unknown canvas op '%s'", kind);
    }
    lv_canvas_finish_layer(canvas, &layer);
    ue_gfx_release(image);
}

#define LIST_MAX_BYTES (256 * 1024)
#define LIST_MAX_BATCHES 256

typedef struct {
    char *json;
    size_t len;
    bool norm;
} list_batch_t;

typedef struct {
    int n;
    size_t bytes;
    bool broken;
    list_batch_t batch[LIST_MAX_BATCHES];
} draw_list_t;

static void list_clear(draw_list_t *list)
{
    for (int i = 0; i < list->n; i++) {
        ue_gfx_free(list->batch[i].json);
    }
    list->n = 0;
    list->bytes = 0;
}

static void list_free(void *p)
{
    if (p) {
        list_clear(p);
        lv_free(p);
    }
}

static draw_list_t *canvas_list(lv_obj_t *canvas, bool create)
{
    ue_meta_t *meta = ue_meta(canvas);
    if (!meta) {
        return NULL;
    }
    draw_list_t *list = meta->owned[UE_OWN_WIDGET3].p;
    if (!list && create) {
        list = lv_zalloc(sizeof(*list));
        if (list) {
            ue_own(canvas, UE_OWN_WIDGET3, list, list_free);
        }
    }
    return list;
}

static bool list_append(draw_list_t *list, const cJSON *ops, bool norm)
{
    char *text = cJSON_PrintUnformatted(ops);
    if (!text) {
        return false;
    }
    size_t len = strlen(text);
    bool ok = false;
    if (list->n < LIST_MAX_BATCHES && list->bytes + len <= LIST_MAX_BYTES) {
        ue_ctx_t quiet_ctx = {.rep = &(ui_engine_report_t){0}};
        char *copy = ue_gfx_alloc(len + 1, &quiet_ctx);
        if (copy) {
            memcpy(copy, text, len + 1);
            list->batch[list->n++] = (list_batch_t){copy, len, norm};
            list->bytes += len;
            ok = true;
        }
    }
    cJSON_free(text);
    return ok;
}

static void list_mark_broken(draw_list_t *list)
{
    list_clear(list);
    list->broken = true;
}

void ue_canvas_list_reset(lv_obj_t *canvas, const cJSON *fill_op)
{
    draw_list_t *list = canvas_list(canvas, true);
    if (!list) {
        return;
    }
    list_clear(list);
    list->broken = false;
    if (fill_op) {
        cJSON *ops = cJSON_CreateArray();
        if (!ops || !cJSON_AddItemToArray(ops, cJSON_Duplicate(fill_op, true)) ||
            !list_append(list, ops, false)) {
            list_mark_broken(list);
        }
        cJSON_Delete(ops);
    }
}

void ue_canvas_list_break(lv_obj_t *canvas)
{
    draw_list_t *list = canvas_list(canvas, true);
    if (list) {
        list_mark_broken(list);
    }
}

/** Records the first @p done ops; a fill/clear supersedes everything before it. */
static void list_record(lv_obj_t *canvas, const cJSON *ops, int done, bool norm)
{
    draw_list_t *list = canvas_list(canvas, true);
    if (!list || done < 1) {
        return;
    }
    int start = 0, i = 0;
    const cJSON *op;
    cJSON_ArrayForEach(op, ops) {
        if (i >= done) {
            break;
        }
        const char *kind = arg_string(op, "op", "");
        if (!strcmp(kind, "fill") || !strcmp(kind, "clear")) {
            start = i;
            list_clear(list);
            list->broken = false;
        }
        i++;
    }
    if (list->broken) {
        return;
    }
    cJSON *slice = cJSON_CreateArray();
    i = 0;
    cJSON_ArrayForEach(op, ops) {
        if (i >= done) {
            break;
        }
        if (i++ >= start && slice &&
            !cJSON_AddItemToArray(slice, cJSON_Duplicate(op, true))) {
            cJSON_Delete(slice);
            slice = NULL;
        }
    }
    if (!slice || !list_append(list, slice, norm)) {
        list_mark_broken(list);
    }
    cJSON_Delete(slice);
}

bool ue_canvas_list_replayable(lv_obj_t *canvas)
{
    draw_list_t *list = canvas_list(canvas, false);
    return !list || !list->broken;
}

bool ue_canvas_list_replay(lv_obj_t *canvas, ue_ctx_t *ctx)
{
    draw_list_t *list = canvas_list(canvas, false);
    if (!list) {
        return true;
    }
    if (list->broken) {
        return false;
    }
    int failures = 0;
    char first_error[96] = "";
    for (int b = 0; b < list->n; b++) {
        cJSON *ops = cJSON_ParseWithLength(list->batch[b].json, list->batch[b].len);
        const cJSON *op;
        cJSON_ArrayForEach(op, ops) {
            ui_engine_report_t rep = {0};
            ue_ctx_t op_ctx = {.rep = &rep};
            draw_op(canvas, op, list->batch[b].norm, &op_ctx);
            if (op_ctx.failed && !failures++) {
                snprintf(first_error, sizeof(first_error), "%s", rep.error);
            }
        }
        cJSON_Delete(ops);
    }
    if (failures) {
        ue_warn(ctx, "canvas redraw: %d operation(s) failed, first: %s", failures, first_error);
    }
    lv_obj_invalidate(canvas);
    return true;
}

void ue_canvas_list_describe(lv_obj_t *canvas, cJSON *out)
{
    draw_list_t *list = canvas_list(canvas, false);
    cJSON *o = cJSON_AddObjectToObject(out, "display_list");
    cJSON_AddNumberToObject(o, "batches", list ? list->n : 0);
    cJSON_AddNumberToObject(o, "bytes", list ? list->bytes : 0);
    cJSON_AddBoolToObject(o, "replayable", !list || !list->broken);
}

static cJSON *canvas_result(lv_obj_t *canvas, const char *id, const char *count, int n)
{
    lv_draw_buf_t *buf = lv_canvas_get_draw_buf(canvas);
    cJSON *out = cJSON_CreateObject();
    cJSON_AddStringToObject(out, "id", id);
    cJSON_AddNumberToObject(out, "width", buf->header.w);
    cJSON_AddNumberToObject(out, "height", buf->header.h);
    cJSON_AddNumberToObject(out, count, n);
    return out;
}

cJSON *ui_engine_canvas_draw(const cJSON *args, ui_engine_report_t *rep)
{
    ue_ctx_t ctx = {.rep = rep};
    const char *id = arg_string(args, "id", "canvas");
    const cJSON *ops = ue_get(args, "ops");
    if (!cJSON_IsArray(ops) || cJSON_GetArraySize(ops) > MAX_OPS) {
        ue_fail(&ctx, "'ops' must be an array of at most %d drawing operations", MAX_OPS);
        return NULL;
    }
    if (!ue_begin(&ctx, false)) {
        return NULL;
    }
    bool missing = ue_find(id) == NULL;
    ue_end();
    if (missing) {
        cJSON *node = cJSON_CreateObject();
        cJSON_AddStringToObject(node, "type", "canvas");
        cJSON_AddStringToObject(node, "id", id);
        static const char *const props[] = {"w", "h", "format", "bg", "on_rotate"};
        for (size_t i = 0; i < sizeof(props) / sizeof(props[0]); i++) {
            const cJSON *value = ue_get(args, props[i]);
            if (value) {
                cJSON_AddItemToObject(node, props[i], cJSON_Duplicate(value, true));
            }
        }
        esp_err_t err = ui_engine_render(node, arg_string(args, "parent", NULL), true, rep);
        cJSON_Delete(node);
        if (err != ESP_OK) {
            return NULL;
        }
    }
    if (!ue_begin(&ctx, true)) {
        return NULL;
    }
    lv_obj_t *canvas = ue_canvas_find(id, &ctx);
    int done = 0;
    const cJSON *op;
    if (canvas) {
        ue_canvas_changed(canvas);
        cJSON_ArrayForEach(op, ops) {
            snprintf(ctx.path, sizeof(ctx.path), "ops[%d]", done);
            if (!cJSON_IsObject(op)) {
                ue_fail(&ctx, "operation must be an object");
                break;
            }
            draw_op(canvas, op, cJSON_IsTrue(ue_get(args, "normalized")), &ctx);
            if (ctx.failed) {
                break;
            }
            done++;
        }
        list_record(canvas, ops, done, cJSON_IsTrue(ue_get(args, "normalized")));
        lv_obj_invalidate(canvas);
    }
    cJSON *out = ctx.failed ? NULL : canvas_result(canvas, id, "drawn", done);
    if (ctx.failed) {
        size_t len = strlen(rep->error);
        snprintf(rep->error + len, sizeof(rep->error) - len, " (%d operations applied before)", done);
    }
    ue_end();
    return out;
}

static bool pixel_color(const cJSON *value, const cJSON *palette, lv_color_t *color,
                         ue_ctx_t *ctx)
{
    if (palette) {
        if (!cJSON_IsNumber(value) || value->valuedouble != value->valueint ||
            value->valueint < 0 || value->valueint >= cJSON_GetArraySize(palette)) {
            ue_fail(ctx, "palette index out of range");
            return false;
        }
        value = cJSON_GetArrayItem(palette, value->valueint);
    }
    if (!ue_parse_color(value, color)) {
        ue_fail(ctx, "invalid pixel color");
        return false;
    }
    return true;
}

cJSON *ui_engine_canvas_set_pixels(const cJSON *args, ui_engine_report_t *rep)
{
    ue_ctx_t ctx = {.rep = rep};
    if (!ue_begin(&ctx, true)) {
        return NULL;
    }
    const char *id = arg_string(args, "id", "canvas");
    lv_obj_t *canvas = ue_canvas_find(id, &ctx);
    cJSON *out = NULL;
    uint8_t *raw = NULL;
    if (!canvas) {
        goto end;
    }
    ue_canvas_changed(canvas);
    lv_draw_buf_t *buf = lv_canvas_get_draw_buf(canvas);
    int x = ue_gfx_int(args, "x", 0, -COORD_LIMIT, COORD_LIMIT, &ctx);
    int y = ue_gfx_int(args, "y", 0, -COORD_LIMIT, COORD_LIMIT, &ctx);
    int scale = ue_gfx_int(args, "scale", 1, 1, 64, &ctx);
    unsigned opa = opacity(args, &ctx);
    const cJSON *points = ue_get(args, "points");
    const cJSON *rows = ue_get(args, "rows");
    const cJSON *palette = ue_get(args, "palette");
    const cJSON *pixels = ue_get(args, palette ? "indices" : "pixels");
    const char *indices_str = cJSON_GetStringValue(ue_get(args, "indices_str"));
    const char *data = cJSON_GetStringValue(ue_get(args, "data"));
    int forms = (points != NULL) + (rows != NULL) + (pixels != NULL) +
                (indices_str != NULL) + (data != NULL);
    if (forms != 1 || (palette && (!cJSON_IsArray(palette) || !cJSON_GetArraySize(palette) ||
                                  cJSON_GetArraySize(palette) > 256))) {
        ue_fail(&ctx, "give exactly one of points, rows, pixels, indices, indices_str or data");
        goto end;
    }
    int pw = ue_gfx_int(args, "w", 0, 1, UE_GFX_MAX_SIDE, &ctx);
    int ph = ue_gfx_int(args, "h", 0, 1, UE_GFX_MAX_SIDE, &ctx);
    if (rows && cJSON_IsArray(rows)) {
        ph = cJSON_GetArraySize(rows);
        pw = cJSON_GetArraySize(cJSON_GetArrayItem(rows, 0));
    }
    size_t raw_len = 0;
    int bpp = 0;
    const char *format = arg_string(args, "format", "rgb565");
    if (data) {
        bpp = !strcmp(format, "rgb565") ? 2 : !strcmp(format, "rgb888") ? 3 :
              !strcmp(format, "rgba8888") ? 4 : !strcmp(format, "l8") ? 1 : 0;
        if (!bpp) {
            ue_fail(&ctx, "raw format must be rgb565 (little-endian), rgb888, rgba8888 or l8");
        } else {
            raw = ue_gfx_base64(data, &raw_len, &ctx);
        }
    }
    if (points) {
        if (!cJSON_IsArray(points) || cJSON_GetArraySize(points) > 65536) {
            ue_fail(&ctx, "'points' must be an array of up to 65536 {x,y,color,opa?} objects");
        }
    } else if (pw < 1 || ph < 1 || pw > UE_GFX_MAX_SIDE || ph > UE_GFX_MAX_SIDE ||
               (data && raw_len != (size_t)pw * ph * bpp) ||
               (pixels && (!cJSON_IsArray(pixels) || cJSON_GetArraySize(pixels) != pw * ph)) ||
               (indices_str && (!palette || strlen(indices_str) != (size_t)pw * ph))) {
        ue_fail(&ctx, "pixel data length must match w*h; rows must be rectangular");
    }
    if (ctx.failed) {
        goto end;
    }
    ue_canvas_list_break(canvas);
    int count = points ? cJSON_GetArraySize(points) : pw * ph;
    const cJSON *entry = points ? points->child : pixels ? pixels->child : NULL;
    const cJSON *row = rows ? rows->child : NULL;
    const cJSON *cell = row ? row->child : NULL;
    for (int i = 0; i < count; i++) {
        int px = x + (points ? 0 : i % pw * scale);
        int py = y + (points ? 0 : i / pw * scale);
        lv_color_t color = lv_color_black();
        unsigned alpha = opa;
        if (points) {
            if (!cJSON_IsObject(entry) || !ue_get(entry, "x") || !ue_get(entry, "y") ||
                !ue_get(entry, "color")) {
                ue_fail(&ctx, "points require {x,y,color,opa?} objects");
                break;
            }
            px += ue_gfx_int(entry, "x", 0, -COORD_LIMIT, COORD_LIMIT, &ctx);
            py += ue_gfx_int(entry, "y", 0, -COORD_LIMIT, COORD_LIMIT, &ctx);
            color = color_arg(entry, "color", 0, &ctx);
            alpha = alpha * opacity(entry, &ctx) / 255;
            entry = entry->next;
        } else if (raw) {
            const uint8_t *p = raw + (size_t)i * bpp;
            if (bpp == 2) {
                uint16_t c = p[0] | ((uint16_t)p[1] << 8);
                color = lv_color_make((c >> 11) * 255 / 31,
                                       ((c >> 5) & 63) * 255 / 63, (c & 31) * 255 / 31);
            } else if (bpp == 1) {
                color = lv_color_make(p[0], p[0], p[0]);
            } else {
                color = lv_color_make(p[0], p[1], p[2]);
                if (bpp == 4) {
                    alpha = alpha * p[3] / 255;
                }
            }
        } else if (indices_str) {
            char c = indices_str[i];
            const char *alphabet = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz+/";
            const char *found = strchr(alphabet, c);
            cJSON index = {.type = cJSON_Number, .valueint = found ? found - alphabet : -1,
                            .valuedouble = found ? found - alphabet : -1};
            pixel_color(&index, palette, &color, &ctx);
        } else {
            if (rows) {
                if (i % pw == 0) {
                    if (!cJSON_IsArray(row) || cJSON_GetArraySize(row) != pw) {
                        ue_fail(&ctx, "rows must be rectangular arrays of colors or palette indices");
                        break;
                    }
                    cell = row->child;
                    row = row->next;
                }
                pixel_color(cell, palette, &color, &ctx);
                cell = cell ? cell->next : NULL;
            } else {
                pixel_color(entry, palette, &color, &ctx);
                entry = entry ? entry->next : NULL;
            }
        }
        if (ctx.failed) {
            break;
        }
        /* Bound work to the visible area even for large scaled/offscreen inputs. */
        for (int sy = LV_MAX(0, -py); sy < scale && py + sy < buf->header.h; sy++) {
            for (int sx = LV_MAX(0, -px); sx < scale && px + sx < buf->header.w; sx++) {
                put_pixel(buf, px + sx, py + sy, color, alpha);
            }
        }
    }
    lv_obj_invalidate(canvas);
    if (!ctx.failed) {
        out = canvas_result(canvas, id, "pixels", count);
    }
end:
    ue_gfx_free(raw);
    ue_end();
    return out;
}
