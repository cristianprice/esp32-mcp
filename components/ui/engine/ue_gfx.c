#include <limits.h>
#include <math.h>
#include <stdatomic.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_jpeg_dec.h"
#include "esp_jpeg_enc.h"
#include "mbedtls/base64.h"
#include "src/libs/lodepng/lodepng.h"
#include "src/core/lv_obj_draw_private.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include "ue_gfx.h"

#define GFX_ALIGN LV_MAX(16, LV_DRAW_BUF_ALIGN)
#define GFX_LIMIT ((size_t)CONFIG_UI_ENGINE_GFX_MEM_KB * 1024)
#define GFX_MAX_REFS 32

typedef struct {
    char name[UE_ID_MAX];
    ue_gfx_image_t *image;
} image_ref_t;

static image_ref_t s_refs[GFX_MAX_REFS];
static _Atomic size_t s_used;

int ue_gfx_int(const cJSON *args, const char *key, int def, int min, int max, ue_ctx_t *ctx)
{
    const cJSON *j = ue_get(args, key);
    if (!j) {
        return def;
    }
    if (!cJSON_IsNumber(j) || !isfinite(j->valuedouble) || j->valuedouble < min ||
        j->valuedouble > max || j->valuedouble != trunc(j->valuedouble)) {
        ue_fail(ctx, "'%s' must be an integer in %d..%d", key, min, max);
        return def;
    }
    return (int)j->valuedouble;
}

static bool reserve(size_t bytes, ue_ctx_t *ctx)
{
    size_t used = atomic_load(&s_used);
    do {
        if (!bytes || bytes > GFX_LIMIT || used > GFX_LIMIT - bytes) {
            ue_fail(ctx, "graphics memory budget exceeded (%u KB)", CONFIG_UI_ENGINE_GFX_MEM_KB);
            return false;
        }
    } while (!atomic_compare_exchange_weak(&s_used, &used, used + bytes));
    return true;
}

void *ue_gfx_alloc(size_t bytes, ue_ctx_t *ctx)
{
    if (!reserve(bytes, ctx)) {
        return NULL;
    }
#ifdef CONFIG_SPIRAM
    const uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
#else
    const uint32_t caps = MALLOC_CAP_8BIT;
#endif
    void *base = heap_caps_aligned_alloc(GFX_ALIGN, bytes + GFX_ALIGN, caps);
    if (!base) {
        atomic_fetch_sub(&s_used, bytes);
        ue_fail(ctx, "out of graphics memory");
        return NULL;
    }
    *(size_t *)base = bytes;
    return (uint8_t *)base + GFX_ALIGN;
}

void ue_gfx_free(void *ptr)
{
    if (ptr) {
        void *base = (uint8_t *)ptr - GFX_ALIGN;
        atomic_fetch_sub(&s_used, *(size_t *)base);
        heap_caps_free(base);
    }
}

cJSON *ue_gfx_info(void)
{
    cJSON *out = cJSON_CreateObject();
    cJSON_AddNumberToObject(out, "used_bytes", atomic_load(&s_used));
    cJSON_AddNumberToObject(out, "limit_bytes", GFX_LIMIT);
    cJSON_AddNumberToObject(out, "max_side", UE_GFX_MAX_SIDE);
    int count = 0;
    for (int i = 0; i < GFX_MAX_REFS; i++) {
        count += s_refs[i].image != NULL;
    }
    cJSON_AddNumberToObject(out, "loaded_images", count);
    return out;
}

ue_gfx_image_t *ue_gfx_create(int w, int h, lv_color_format_t cf, ue_ctx_t *ctx)
{
    if (w < 1 || h < 1 || w > UE_GFX_MAX_SIDE || h > UE_GFX_MAX_SIDE) {
        ue_fail(ctx, "image dimensions must be 1..%d pixels per side", UE_GFX_MAX_SIDE);
        return NULL;
    }
    ue_gfx_image_t *image = lv_zalloc(sizeof(*image));
    if (!image) {
        ue_fail(ctx, "out of memory");
        return NULL;
    }
    uint32_t stride = lv_draw_buf_width_to_stride(w, cf);
    size_t bytes = (size_t)stride * h;
    void *data = ue_gfx_alloc(bytes, ctx);
    if (!data) {
        lv_free(image);
        return NULL;
    }
    memset(data, 0, bytes);
    if (lv_draw_buf_init(&image->draw, w, h, cf, stride, data, bytes) != LV_RESULT_OK) {
        ue_gfx_free(data);
        lv_free(image);
        ue_fail(ctx, "cannot initialize image buffer");
        return NULL;
    }
    image->refs = 1;
    return image;
}

void ue_gfx_release(void *ptr)
{
    ue_gfx_image_t *image = ptr;
    if (image && --image->refs == 0) {
        lv_image_cache_drop(&image->draw);
        ue_gfx_free(image->draw.data);
        lv_free(image);
    }
}

uint8_t *ue_gfx_base64(const char *text, size_t *len, ue_ctx_t *ctx)
{
    if (!text) {
        ue_fail(ctx, "'src' must be base64 PNG, JPEG or BMP data (data URLs accepted)");
        return NULL;
    }
    if (!strncmp(text, "data:", 5)) {
        const char *comma = strchr(text, ',');
        if (!comma || comma - text < 7 || strncmp(comma - 7, ";base64", 7)) {
            ue_fail(ctx, "data URL must use base64 encoding");
            return NULL;
        }
        text = comma + 1;
    }
    size_t n = strlen(text);
    if (!n || n > 8 * 1024 * 1024) {
        ue_fail(ctx, "base64 data must be nonempty and at most 8 MB");
        return NULL;
    }
    size_t capacity = n / 4 * 3 + 3;
    uint8_t *data = ue_gfx_alloc(capacity, ctx);
    if (!data) {
        return NULL;
    }
    if (mbedtls_base64_decode(data, capacity, len, (const uint8_t *)text, n) || !*len) {
        ue_gfx_free(data);
        ue_fail(ctx, "invalid base64 data");
        return NULL;
    }
    return data;
}

static ue_gfx_image_t *decode_png(const uint8_t *data, size_t len, ue_ctx_t *ctx)
{
    LodePNGState state;
    lodepng_state_init(&state);
    unsigned w = 0, h = 0;
    unsigned error = lodepng_inspect(&w, &h, &state, data, len);
    lv_draw_buf_t *decoded = NULL;
    ue_gfx_image_t *image = NULL;
    size_t scratch = 0;
    if (!error && w && h && w <= UE_GFX_MAX_SIDE && h <= UE_GFX_MAX_SIDE) {
        /* Bound decompression/reallocation scratch before invoking the PNG decoder. */
        size_t peak = (size_t)w * h * 16 + len * 2 + 65536;
        if (reserve(peak, ctx)) {
            scratch = peak;
        }
    }
    if (scratch) {
        state.decoder.read_text_chunks = 0;
        state.decoder.remember_unknown_chunks = 0;
        state.decoder.max_icc_size = 65536;
        state.decoder.max_text_size = 65536;
        state.decoder.zlibsettings.max_output_size = ((size_t)w * 8 + 16) * h + 1024;
        /* LVGL's bundled LodePNG returns a draw buffer, not upstream's raw pointer. */
        error = lodepng_decode((unsigned char **)&decoded, &w, &h, &state, data, len);
        if (!error) {
            const uint8_t *rgba = decoded->data;
            bool opaque = true;
            for (size_t i = 0; i < (size_t)w * h; i++) {
                if (rgba[i * 4 + 3] != 255) {
                    opaque = false;
                    break;
                }
            }
            image = ue_gfx_create(w, h, opaque ? LV_COLOR_FORMAT_RGB565 :
                                  LV_COLOR_FORMAT_ARGB8888, ctx);
            if (image) {
                for (unsigned y = 0; y < h; y++) {
                    uint8_t *row = image->draw.data + y * image->draw.header.stride;
                    for (unsigned x = 0; x < w; x++) {
                        const uint8_t *p = rgba + ((size_t)y * w + x) * 4;
                        if (opaque) {
                            ((uint16_t *)row)[x] = ((p[0] >> 3) << 11) |
                                                   ((p[1] >> 2) << 5) | (p[2] >> 3);
                        } else {
                            row[x * 4] = p[2];
                            row[x * 4 + 1] = p[1];
                            row[x * 4 + 2] = p[0];
                            row[x * 4 + 3] = p[3];
                        }
                    }
                }
            }
        }
    }
    if (decoded) {
        lv_draw_buf_destroy(decoded);
    }
    lodepng_state_cleanup(&state);
    if (scratch) {
        atomic_fetch_sub(&s_used, scratch);
    }
    if (!image && !ctx->failed) {
        ue_fail(ctx, "invalid PNG, oversized dimensions, or insufficient graphics memory");
    }
    return image;
}

static ue_gfx_image_t *decode_jpeg(uint8_t *data, size_t len, ue_ctx_t *ctx)
{
    jpeg_dec_config_t cfg = DEFAULT_JPEG_DEC_CONFIG();
    cfg.output_type = JPEG_PIXEL_FORMAT_RGB565_LE;
    jpeg_dec_handle_t dec = NULL;
    jpeg_dec_io_t io = {.inbuf = data, .inbuf_len = (int)len};
    jpeg_dec_header_info_t header = {0};
    ue_gfx_image_t *image = NULL;
    uint8_t *raw = NULL;
    int bytes = 0;
    if (jpeg_dec_open(&cfg, &dec) == JPEG_ERR_OK &&
        jpeg_dec_parse_header(dec, &io, &header) == JPEG_ERR_OK &&
        header.width && header.height && header.width <= UE_GFX_MAX_SIDE &&
        header.height <= UE_GFX_MAX_SIDE &&
        jpeg_dec_get_outbuf_len(dec, &bytes) == JPEG_ERR_OK && bytes > 0) {
        raw = ue_gfx_alloc(bytes, ctx);
        if (raw) {
            io.outbuf = raw;
            if (jpeg_dec_process(dec, &io) == JPEG_ERR_OK) {
                image = ue_gfx_create(header.width, header.height, LV_COLOR_FORMAT_RGB565, ctx);
                if (image) {
                    for (unsigned y = 0; y < header.height; y++) {
                        memcpy(image->draw.data + y * image->draw.header.stride,
                               raw + (size_t)y * header.width * 2, header.width * 2);
                    }
                }
            }
        }
    }
    ue_gfx_free(raw);
    if (dec) {
        jpeg_dec_close(dec);
    }
    if (!image && !ctx->failed) {
        ue_fail(ctx, "invalid or unsupported JPEG (max %d pixels per side)", UE_GFX_MAX_SIDE);
    }
    return image;
}

static uint32_t read_le(const uint8_t *p, int count)
{
    uint32_t value = 0;
    for (int i = 0; i < count; i++) {
        value |= (uint32_t)p[i] << (8 * i);
    }
    return value;
}

static ue_gfx_image_t *decode_bmp(const uint8_t *data, size_t len, ue_ctx_t *ctx)
{
    if (len < 54 || read_le(data + 14, 4) < 40 || read_le(data + 26, 2) != 1 ||
        read_le(data + 30, 4) != 0) {
        ue_fail(ctx, "BMP must use an uncompressed Windows header with 24 or 32 bpp");
        return NULL;
    }
    int32_t w = (int32_t)read_le(data + 18, 4);
    int32_t sh = (int32_t)read_le(data + 22, 4);
    unsigned bpp = read_le(data + 28, 2);
    size_t offset = read_le(data + 10, 4);
    if (w < 1 || w > UE_GFX_MAX_SIDE || !sh || sh < -UE_GFX_MAX_SIDE ||
        sh > UE_GFX_MAX_SIDE || (bpp != 24 && bpp != 32)) {
        ue_fail(ctx, "invalid BMP dimensions or pixel format");
        return NULL;
    }
    int h = sh < 0 ? -sh : sh;
    size_t stride = ((size_t)w * bpp + 31) / 32 * 4;
    if (offset < 54 || offset > len || stride * h > len - offset) {
        ue_fail(ctx, "truncated BMP data");
        return NULL;
    }
    ue_gfx_image_t *image = ue_gfx_create(w, h, LV_COLOR_FORMAT_RGB565, ctx);
    if (image) {
        for (int y = 0; y < h; y++) {
            const uint8_t *row = data + offset + (sh < 0 ? y : h - 1 - y) * stride;
            uint16_t *out = (uint16_t *)(image->draw.data + y * image->draw.header.stride);
            for (int x = 0; x < w; x++) {
                const uint8_t *p = row + x * (bpp / 8);
                out[x] = ((p[2] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[0] >> 3);
            }
        }
    }
    return image;
}

ue_gfx_image_t *ue_gfx_source(const cJSON *args, ue_ctx_t *ctx)
{
    const char *ref = cJSON_GetStringValue(ue_get(args, "ref"));
    if (ref) {
        for (int i = 0; i < GFX_MAX_REFS; i++) {
            if (s_refs[i].image && !strcmp(ref, s_refs[i].name)) {
                s_refs[i].image->refs++;
                return s_refs[i].image;
            }
        }
        ue_fail(ctx, "image ref '%s' not found", ref);
        return NULL;
    }
    size_t len = 0;
    uint8_t *data = ue_gfx_base64(cJSON_GetStringValue(ue_get(args, "src")), &len, ctx);
    if (!data) {
        return NULL;
    }
    ue_gfx_image_t *image = NULL;
    if (len >= 8 && !memcmp(data, "\x89PNG\r\n\x1a\n", 8)) {
        image = decode_png(data, len, ctx);
    } else if (len >= 2 && data[0] == 0xff && data[1] == 0xd8) {
        image = decode_jpeg(data, len, ctx);
    } else if (len >= 2 && data[0] == 'B' && data[1] == 'M') {
        image = decode_bmp(data, len, ctx);
    } else {
        ue_fail(ctx, "unsupported image: use PNG, JPEG or BMP");
    }
    ue_gfx_free(data);
    return image;
}

cJSON *ui_engine_image_load(const cJSON *args, ui_engine_report_t *rep)
{
    ue_ctx_t ctx = {.rep = rep};
    const char *name = cJSON_GetStringValue(ue_get(args, "name"));
    if (!name || !name[0] || strlen(name) >= UE_ID_MAX) {
        ue_fail(&ctx, "'name' must contain 1..%d bytes", UE_ID_MAX - 1);
        return NULL;
    }
    if (!ue_begin(&ctx, false)) {
        return NULL;
    }
    int slot = -1;
    for (int i = 0; i < GFX_MAX_REFS; i++) {
        if (!strcmp(s_refs[i].name, name) && s_refs[i].image) {
            slot = i;
            break;
        }
        if (!s_refs[i].image && slot < 0) {
            slot = i;
        }
    }
    cJSON *out = NULL;
    if (slot < 0) {
        ue_fail(&ctx, "at most %d named images may be loaded; unload unused refs", GFX_MAX_REFS);
    } else {
        ue_gfx_image_t *image = ue_gfx_source(args, &ctx);
        if (image) {
            ue_gfx_release(s_refs[slot].image);
            s_refs[slot].image = image;
            strlcpy(s_refs[slot].name, name, sizeof(s_refs[slot].name));
            out = cJSON_CreateObject();
            cJSON_AddStringToObject(out, "ref", name);
            cJSON_AddNumberToObject(out, "width", image->draw.header.w);
            cJSON_AddNumberToObject(out, "height", image->draw.header.h);
            cJSON_AddNumberToObject(out, "bytes", image->draw.data_size);
        }
    }
    ue_end();
    return out;
}

cJSON *ui_engine_image_unload(const char *ref, ui_engine_report_t *rep)
{
    ue_ctx_t ctx = {.rep = rep};
    if (!ref || !ue_begin(&ctx, false)) {
        if (!ref) {
            ue_fail(&ctx, "'ref' is required");
        }
        return NULL;
    }
    cJSON *out = NULL;
    for (int i = 0; i < GFX_MAX_REFS; i++) {
        if (s_refs[i].image && !strcmp(s_refs[i].name, ref)) {
            ue_gfx_release(s_refs[i].image);
            memset(&s_refs[i], 0, sizeof(s_refs[i]));
            out = cJSON_CreateObject();
            cJSON_AddStringToObject(out, "unloaded", ref);
            break;
        }
    }
    if (!out) {
        ue_fail(&ctx, "image ref '%s' not found", ref);
    }
    ue_end();
    return out;
}

static bool encode_jpeg(const lv_draw_buf_t *draw, const cJSON *args,
                        ui_engine_image_t *out, ue_ctx_t *ctx)
{
    int sw = draw->header.w, sh = draw->header.h;
    int x = ue_gfx_int(args, "x", 0, 0, sw - 1, ctx);
    int y = ue_gfx_int(args, "y", 0, 0, sh - 1, ctx);
    int w = ue_gfx_int(args, "w", sw - x, 1, sw - x, ctx);
    int h = ue_gfx_int(args, "h", sh - y, 1, sh - y, ctx);
    int max_w = ue_gfx_int(args, "max_width", w, 1, UE_GFX_MAX_SIDE, ctx);
    int max_h = ue_gfx_int(args, "max_height", h, 1, UE_GFX_MAX_SIDE, ctx);
    int quality = ue_gfx_int(args, "quality", 85, 1, 100, ctx);
    if (ctx->failed) {
        return false;
    }
    double scale = fmin(1.0, fmin((double)max_w / w, (double)max_h / h));
    int ow = LV_MAX(1, (int)(w * scale)), oh = LV_MAX(1, (int)(h * scale));
    size_t rgb_len = (size_t)ow * oh * 3;
    uint8_t *rgb = ue_gfx_alloc(rgb_len, ctx);
    if (!rgb) {
        return false;
    }
    for (int dy = 0; dy < oh; dy++) {
        for (int dx = 0; dx < ow; dx++) {
            unsigned r = 0, g = 0, b = 0, count = 0;
            int x0 = x + dx * w / ow, x1 = x + (dx + 1) * w / ow;
            int y0 = y + dy * h / oh, y1 = y + (dy + 1) * h / oh;
            for (int sy = y0; sy < y1; sy++) {
                const uint8_t *row = draw->data + sy * draw->header.stride;
                for (int sx = x0; sx < x1; sx++) {
                    if (draw->header.cf == LV_COLOR_FORMAT_RGB565) {
                        uint16_t c = ((const uint16_t *)row)[sx];
                        r += ((c >> 11) * 255 + 15) / 31;
                        g += (((c >> 5) & 63) * 255 + 31) / 63;
                        b += ((c & 31) * 255 + 15) / 31;
                    } else {
                        const uint8_t *p = row + sx * 4;
                        r += p[2] * p[3] / 255;
                        g += p[1] * p[3] / 255;
                        b += p[0] * p[3] / 255;
                    }
                    count++;
                }
            }
            uint8_t *p = rgb + ((size_t)dy * ow + dx) * 3;
            p[0] = r / count;
            p[1] = g / count;
            p[2] = b / count;
        }
    }
    jpeg_enc_config_t cfg = DEFAULT_JPEG_ENC_CONFIG();
    cfg.width = ow;
    cfg.height = oh;
    cfg.src_type = JPEG_PIXEL_FORMAT_RGB888;
    cfg.quality = quality;
    jpeg_enc_handle_t enc = NULL;
    /* A small, high-quality JPEG can exceed its uncompressed pixel count. */
    size_t capacity = (size_t)ow * oh * 4 + 4096;
    uint8_t *encoded = ue_gfx_alloc(capacity, ctx);
    int len = 0;
    bool ok = encoded && jpeg_enc_open(&cfg, &enc) == JPEG_ERR_OK &&
              jpeg_enc_process(enc, rgb, rgb_len, encoded, capacity, &len) == JPEG_ERR_OK &&
              len > 0;
    if (enc) {
        jpeg_enc_close(enc);
    }
    ue_gfx_free(rgb);
    if (!ok) {
        ue_gfx_free(encoded);
        if (!ctx->failed) {
            ue_fail(ctx, "JPEG encoding failed");
        }
        return false;
    }
    *out = (ui_engine_image_t){.data = encoded, .len = len, .width = ow, .height = oh};
    return true;
}

esp_err_t ui_engine_screenshot(const cJSON *args, bool canvas_only,
                               ui_engine_image_t *out, ui_engine_report_t *rep)
{
    memset(out, 0, sizeof(*out));
    ue_ctx_t ctx = {.rep = rep};
    if (!ue_begin(&ctx, false)) {
        return ESP_FAIL;
    }
    const char *id = cJSON_GetStringValue(ue_get(args, "id"));
    lv_obj_t *obj = canvas_only ? ue_canvas_find(id ? id : "canvas", &ctx) :
                    (id ? ue_find(id) : lv_screen_active());
    ue_gfx_image_t *snapshot = NULL;
    if (!obj) {
        if (!ctx.failed) {
            ue_fail(&ctx, "widget '%s' not found", id ? id : "");
        }
    } else if (canvas_only) {
        lv_draw_buf_t *src = lv_canvas_get_draw_buf(obj);
        snapshot = ue_gfx_create(src->header.w, src->header.h, src->header.cf, &ctx);
        if (snapshot) {
            lv_draw_buf_copy(&snapshot->draw, NULL, src, NULL);
        }
    } else {
        lv_obj_update_layout(obj);
        int ext = lv_obj_get_ext_draw_size(obj);
        snapshot = ue_gfx_create(lv_obj_get_width(obj) + 2 * ext,
                                  lv_obj_get_height(obj) + 2 * ext,
                                  LV_COLOR_FORMAT_RGB565, &ctx);
        if (snapshot && lv_snapshot_take_to_draw_buf(obj, LV_COLOR_FORMAT_RGB565,
                                                     &snapshot->draw) != LV_RESULT_OK) {
            ue_gfx_release(snapshot);
            snapshot = NULL;
            ue_fail(&ctx, "snapshot rendering failed");
        }
    }
    ue_end();
    bool ok = snapshot && encode_jpeg(&snapshot->draw, args, out, &ctx);
    if (snapshot) {
        if (ue_begin(&ctx, false)) {
            ue_gfx_release(snapshot);
            ue_end();
        }
    }
    return ok ? ESP_OK : ESP_FAIL;
}

void ui_engine_image_free(ui_engine_image_t *image)
{
    ue_gfx_free(image->data);
    memset(image, 0, sizeof(*image));
}
