#include <stdlib.h>
#include <string.h>
#include "ue_gfx.h"

static ue_gfx_image_t *widget_image(lv_obj_t *obj)
{
    ue_meta_t *meta = ue_meta(obj);
    return meta ? meta->owned[UE_OWN_WIDGET].p : NULL;
}

lv_obj_t *ue_canvas_find(const char *id, ue_ctx_t *ctx)
{
    lv_obj_t *obj = ue_find(id);
    const ue_widget_t *type = ue_type_of(obj);
    if (!type || strcmp(type->type, "canvas") || !widget_image(obj)) {
        ue_fail(ctx, "'%s' is not an initialized canvas", id ? id : "");
        return NULL;
    }
    return obj;
}

static int canvas_dimension(const cJSON *node, const char *key, int old, int parent,
                             ue_ctx_t *ctx)
{
    const cJSON *j = ue_get(node, key);
    if (!j) {
        return old > 0 ? old : parent;
    }
    if (cJSON_IsString(j)) {
        if (!strcmp(j->valuestring, "fill") || !strcmp(j->valuestring, "content")) {
            return parent;
        }
        char *end;
        long pct = strtol(j->valuestring, &end, 10);
        if (end != j->valuestring && !strcmp(end, "%") && pct > 0 && pct <= 100) {
            return LV_MAX(1, parent * pct / 100);
        }
        ue_fail(ctx, "'%s' must be pixels, 1..100%%, or 'fill'", key);
        return 0;
    }
    return ue_gfx_int(node, key, 0, 1, UE_GFX_MAX_SIDE, ctx);
}

static void canvas_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    ue_gfx_image_t *old = widget_image(obj);
    lv_obj_t *parent = lv_obj_get_parent(obj);
    lv_obj_update_layout(parent);
    int w = canvas_dimension(node, "w", old ? old->draw.header.w : 0,
                               lv_obj_get_content_width(parent), ctx);
    int h = canvas_dimension(node, "h", old ? old->draw.header.h : 0,
                               lv_obj_get_content_height(parent), ctx);
    lv_color_format_t cf = old ? old->draw.header.cf : LV_COLOR_FORMAT_RGB565;
    const char *format = ue_get_str(node, "format", ctx);
    if (format) {
        if (!strcmp(format, "rgb565")) {
            cf = LV_COLOR_FORMAT_RGB565;
        } else if (!strcmp(format, "argb8888")) {
            cf = LV_COLOR_FORMAT_ARGB8888;
        } else {
            ue_fail(ctx, "'format' must be rgb565 or argb8888");
        }
    }
    if (ctx->failed) {
        return;
    }
    if (!old || w != old->draw.header.w || h != old->draw.header.h ||
        cf != old->draw.header.cf) {
        ue_gfx_image_t *image = ue_gfx_create(w, h, cf, ctx);
        if (!image) {
            return;
        }
        lv_canvas_set_draw_buf(obj, &image->draw);
        ue_own(obj, UE_OWN_WIDGET, image, ue_gfx_release);
        lv_obj_set_size(obj, w, h);
        if (old) {
            ue_warn(ctx, "canvas buffer resized/reformatted; previous pixels cleared");
        }
    }
    if (ue_get(node, "bg")) {
        lv_color_t color = lv_color_black();
        lv_opa_t opa = LV_OPA_COVER;
        if (cJSON_IsString(ue_get(node, "bg")) &&
            !strcmp(ue_get(node, "bg")->valuestring, "transparent")) {
            opa = LV_OPA_TRANSP;
        } else if (!ue_parse_color(ue_get(node, "bg"), &color)) {
            ue_warn(ctx, "'bg' must be a color or 'transparent'");
            return;
        }
        meta->canvas_parent_w = lv_obj_get_content_width(parent);
        meta->canvas_parent_h = lv_obj_get_content_height(parent);
        lv_canvas_fill_bg(obj, color, opa);
    }
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
}

static void gfx_describe(lv_obj_t *obj, cJSON *out)
{
    ue_gfx_image_t *image = widget_image(obj);
    if (image) {
        cJSON_AddNumberToObject(out, "image_width", image->draw.header.w);
        cJSON_AddNumberToObject(out, "image_height", image->draw.header.h);
        cJSON_AddStringToObject(out, "format", image->draw.header.cf == LV_COLOR_FORMAT_RGB565 ?
                                "rgb565" : "argb8888");
        cJSON_AddNumberToObject(out, "buffer_bytes", image->draw.data_size);

    }
}

static void image_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    if (ue_get(node, "src") || ue_get(node, "ref")) {
        ue_gfx_image_t *image = ue_gfx_source(node, ctx);
        if (!image) {
            return;
        }
        lv_image_set_src(obj, &image->draw);
        ue_own(obj, UE_OWN_WIDGET, image, ue_gfx_release);
    }
    if (ue_get(node, "zoom")) {
        lv_image_set_scale(obj, ue_gfx_int(node, "zoom", 256, 1, 8192, ctx));
    }
    if (ue_get(node, "angle")) {
        lv_image_set_rotation(obj, ue_gfx_int(node, "angle", 0, -3600, 3600, ctx));
    }
    if (ue_get(node, "pivot_x")) {
        lv_image_set_pivot_x(obj, ue_gfx_int(node, "pivot_x", 0, -32768, 32767, ctx));
    }
    if (ue_get(node, "pivot_y")) {
        lv_image_set_pivot_y(obj, ue_gfx_int(node, "pivot_y", 0, -32768, 32767, ctx));
    }
    const char *align = ue_get_str(node, "inner_align", ctx);
    if (align) {
        static const ue_enum_t aligns[] = {
            {"default", LV_IMAGE_ALIGN_DEFAULT}, {"center", LV_IMAGE_ALIGN_CENTER},
            {"stretch", LV_IMAGE_ALIGN_STRETCH}, {"contain", LV_IMAGE_ALIGN_CONTAIN},
            {"cover", LV_IMAGE_ALIGN_COVER}, {"tile", LV_IMAGE_ALIGN_TILE},
            {"top_left", LV_IMAGE_ALIGN_TOP_LEFT}, {NULL, 0},
        };
        int value;
        if (ue_enum(ue_get(node, "inner_align"), aligns, &value, ctx, "inner_align")) {
            lv_image_set_inner_align(obj, value);
        }
    }
}

static const char *const CANVAS_PROPS[] = {"format", "bg", NULL};
static const char *const IMAGE_PROPS[] = {
    "src", "ref", "zoom", "angle", "pivot_x", "pivot_y", "inner_align", NULL,
};

static const ue_widget_t WIDGETS[] = {
    {.type = "canvas", .desc = "Pixel canvas: format rgb565|argb8888, bg color|transparent. "
     "w/h allocate the pixel buffer (max 2048 each); resizing clears pixels. Use canvas_* tools.",
     .create = lv_canvas_create, .apply = canvas_apply, .describe = gfx_describe,
     .props = CANVAS_PROPS, .no_children = true},
    {.type = "image", .desc = "Image from base64 src (PNG/JPEG/BMP or data URL) or loaded ref. "
     "zoom=256 is 1x; angle is tenths of a degree. Recolor via style.image_recolor/_opa.",
     .create = lv_image_create, .apply = image_apply, .describe = gfx_describe,
     .props = IMAGE_PROPS, .no_children = true},
};

size_t ue_widgets_gfx(const ue_widget_t **out)
{
    *out = WIDGETS;
    return sizeof(WIDGETS) / sizeof(WIDGETS[0]);
}
