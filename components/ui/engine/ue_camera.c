#include <string.h>
#include "board_api.h"
#include "ue_gfx.h"

#define CAPTURE_TIMEOUT_MS 3000

static void release_image(ue_gfx_image_t *image, ue_ctx_t *ctx)
{
    if (image && ue_begin(ctx, false)) {
        ue_gfx_release(image);
        ue_end();
    }
}

/** Box-averages the RGB565 @p frame into @p dst, optionally mirrored. */
static void downscale(const board_camera_frame_t *frame, lv_draw_buf_t *dst, bool hflip,
                      bool vflip)
{
    int sw = frame->width, sh = frame->height;
    int ow = dst->header.w, oh = dst->header.h;
    for (int dy = 0; dy < oh; dy++) {
        int y0 = dy * sh / oh, y1 = LV_MAX(y0 + 1, (dy + 1) * sh / oh);
        uint16_t *out = (uint16_t *)(dst->data + (size_t)(vflip ? oh - 1 - dy : dy) *
                                     dst->header.stride);
        for (int dx = 0; dx < ow; dx++) {
            int x0 = dx * sw / ow, x1 = LV_MAX(x0 + 1, (dx + 1) * sw / ow);
            unsigned r = 0, g = 0, b = 0, n = 0;
            for (int sy = y0; sy < y1; sy++) {
                const uint16_t *row = (const uint16_t *)(frame->data + (size_t)sy * frame->stride);
                for (int sx = x0; sx < x1; sx++) {
                    uint16_t c = row[sx];
                    r += c >> 11;
                    g += (c >> 5) & 63;
                    b += c & 31;
                    n++;
                }
            }
            out[hflip ? ow - 1 - dx : dx] = ((r / n) << 11) | ((g / n) << 5) | (b / n);
        }
    }
}

static const char *capture_error(esp_err_t err)
{
    board_camera_status_t status;
    board_camera_status(&status, false);
    switch (err) {
    case ESP_ERR_INVALID_STATE: return "camera busy (another capture is in progress)";
    case ESP_ERR_TIMEOUT: return "camera produced no frame in time";
    case ESP_ERR_NOT_SUPPORTED: return "this board has no camera";
    default: return status.error ? status.error : esp_err_to_name(err);
    }
}

/** Shows @p image (reference transferred) in image widget @p id, creating it if missing. */
static bool show(ue_gfx_image_t *image, const char *id, const char *parent,
                 ui_engine_report_t *rep, ue_ctx_t *ctx)
{
    if (!ue_begin(ctx, false)) {
        return false;
    }
    bool missing = ue_find(id) == NULL;
    ue_end();
    if (missing) {
        cJSON *node = cJSON_CreateObject();
        cJSON_AddStringToObject(node, "type", "image");
        cJSON_AddStringToObject(node, "id", id);
        cJSON_AddStringToObject(node, "w", "100%");
        cJSON_AddStringToObject(node, "h", "100%");
        cJSON_AddStringToObject(node, "inner_align", "contain");
        esp_err_t err = ui_engine_render(node, parent, true, rep);
        cJSON_Delete(node);
        if (err != ESP_OK) {
            ctx->failed = true;
            return false;
        }
    }
    if (!ue_begin(ctx, true)) {
        return false;
    }
    lv_obj_t *obj = ue_find(id);
    const ue_widget_t *type = ue_type_of(obj);
    bool ok = type && !strcmp(type->type, "image");
    if (ok) {
        lv_image_set_src(obj, &image->draw);
        ue_own(obj, UE_OWN_WIDGET, image, ue_gfx_release);
    } else {
        ue_fail(ctx, "'%s' is not an image widget", id);
    }
    ue_end();
    return ok;
}

esp_err_t ui_engine_camera_capture(const cJSON *args, ui_engine_image_t *out, cJSON **info,
                                   ui_engine_report_t *rep)
{
    memset(out, 0, sizeof(*out));
    *info = NULL;
    ue_ctx_t ctx = {.rep = rep};
    int width = ue_gfx_int(args, "width", 640, 160, 1280, &ctx);
    int quality = ue_gfx_int(args, "quality", 70, 10, 95, &ctx);
    bool hflip = cJSON_IsTrue(ue_get(args, "hflip"));
    bool vflip = cJSON_IsTrue(ue_get(args, "vflip"));
    bool on_screen = cJSON_IsTrue(ue_get(args, "show_on_screen"));
    const char *id = cJSON_GetStringValue(ue_get(args, "id"));
    const char *parent = cJSON_GetStringValue(ue_get(args, "parent"));
    if (ctx.failed) {
        return ESP_ERR_INVALID_ARG;
    }
    board_camera_frame_t frame;
    esp_err_t err = board_camera_capture(&frame, CAPTURE_TIMEOUT_MS);
    if (err != ESP_OK) {
        ue_fail(&ctx, "%s", capture_error(err));
        return err;
    }
    width = LV_MIN(width, frame.width);
    int height = LV_MAX(1, (int)((int64_t)width * frame.height / frame.width));
    ue_gfx_image_t *image = NULL;
    if (ue_begin(&ctx, false)) {
        image = ue_gfx_create(width, height, LV_COLOR_FORMAT_RGB565, &ctx);
        ue_end();
    }
    if (image) {
        downscale(&frame, &image->draw, hflip, vflip);
    }
    board_camera_release();
    if (!image) {
        return ESP_FAIL;
    }
    cJSON *jpeg_args = cJSON_CreateObject();
    cJSON_AddNumberToObject(jpeg_args, "quality", quality);
    bool ok = jpeg_args && ue_gfx_jpeg(&image->draw, jpeg_args, out, &ctx);
    cJSON_Delete(jpeg_args);
    if (ok && on_screen) {
        ok = show(image, id ? id : "camera", parent, rep, &ctx);
        if (ok) {
            image = NULL;
        }
    }
    release_image(image, &ctx);
    if (!ok) {
        ui_engine_image_free(out);
        return ESP_FAIL;
    }
    cJSON *o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "width", out->width);
    cJSON_AddNumberToObject(o, "height", out->height);
    cJSON_AddNumberToObject(o, "bytes", out->len);
    cJSON_AddStringToObject(o, "mimeType", "image/jpeg");
    cJSON_AddNumberToObject(o, "sensor_width", frame.width);
    cJSON_AddNumberToObject(o, "sensor_height", frame.height);
    if (on_screen) {
        cJSON_AddStringToObject(o, "shown_in", id ? id : "camera");
    }
    *info = o;
    return ESP_OK;
}
