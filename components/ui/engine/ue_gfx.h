#pragma once

#include "ue_internal.h"

#define UE_GFX_MAX_SIDE 2048

typedef struct {
    lv_draw_buf_t draw;
    unsigned refs;
} ue_gfx_image_t;

void *ue_gfx_alloc(size_t bytes, ue_ctx_t *ctx);
void ue_gfx_free(void *ptr);
ue_gfx_image_t *ue_gfx_create(int w, int h, lv_color_format_t cf, ue_ctx_t *ctx);
void ue_gfx_release(void *image);
ue_gfx_image_t *ue_gfx_source(const cJSON *args, ue_ctx_t *ctx);
uint8_t *ue_gfx_base64(const char *text, size_t *len, ue_ctx_t *ctx);
cJSON *ue_gfx_info(void);
int ue_gfx_int(const cJSON *args, const char *key, int def, int min, int max, ue_ctx_t *ctx);
/** Box-downscales/crops (args x,y,w,h,max_width,max_height,quality) and JPEG-encodes @p draw. */
bool ue_gfx_jpeg(const lv_draw_buf_t *draw, const cJSON *args, ui_engine_image_t *out,
                 ue_ctx_t *ctx);
lv_obj_t *ue_canvas_find(const char *id, ue_ctx_t *ctx);

/* Canvas on_rotate policies (ue_meta_t.on_rotate). */
enum { UE_ROTATE_SCALE, UE_ROTATE_KEEP, UE_ROTATE_CLEAR, UE_ROTATE_REDRAW };

/* Display list: replayable record of successful canvas_draw operations. */
void ue_canvas_list_reset(lv_obj_t *canvas, const cJSON *fill_op);
void ue_canvas_list_break(lv_obj_t *canvas);
bool ue_canvas_list_replayable(lv_obj_t *canvas);
bool ue_canvas_list_replay(lv_obj_t *canvas, ue_ctx_t *ctx);
void ue_canvas_list_describe(lv_obj_t *canvas, cJSON *out);
