/**
 * @file ue_internal.h
 * @brief Shared types and helpers of the UI engine units (engine/ *.c).
 *
 * ue_core.c     public API, LLM screen, ids, limits, tree/report
 * ue_props.c    common node properties (geometry, flags, layout)
 * ue_style.c    style properties, selectors, colors, fonts, symbols
 * ue_w_*.c      widget families (create + apply + describe)
 *
 * Everything here runs with the display lock held.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "cJSON.h"
#include "lvgl.h"
#include "ui_engine.h"

#define UE_ID_MAX 32  /**< Max id length, including the terminator. */
#define UE_META_MAGIC 0x55454D31u  /**< Tags user_data owned by the engine ("UEM1"). */

/** Owned-buffer slots (see ue_own()). */
enum {
    UE_OWN_GRID_COLS,  /**< Grid column template (LVGL keeps the pointer). */
    UE_OWN_GRID_ROWS,  /**< Grid row template. */
    UE_OWN_WIDGET,     /**< Widget-specific (button map, accepted chars, scale labels). */
    UE_OWN_WIDGET2,    /**< Second widget-specific buffer (ctrl map, section styles). */
    UE_OWNED_MAX
};

/** Apply/render context: path for messages, warnings sink, error slot. */
typedef struct {
    ui_engine_report_t *rep;
    char path[96];  /**< e.g. "widgets[0].children[2]" or the id. */
    bool failed;
} ue_ctx_t;

/** Memory a widget keeps pointers to (button maps, grid templates, styles). */
typedef struct {
    void *p;
    void (*free_fn)(void *p);
} ue_owned_t;

struct ue_widget;

/** Per-widget engine data, stored as lv_obj user_data and freed on delete. */
typedef struct {
    uint32_t magic;  /**< UE_META_MAGIC. */
    char id[UE_ID_MAX];
    const struct ue_widget *w;
    ue_owned_t owned[UE_OWNED_MAX];
} ue_meta_t;

/** Widget type registry entry. */
typedef struct ue_widget {
    const char *type;
    const char *desc;
    lv_obj_t *(*create)(lv_obj_t *parent);
    /** Applies the widget-specific keys present in @p node (render and update). */
    void (*apply)(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx);
    /** Adds key state (text, value, ...) for ui_get_tree; may be NULL. */
    void (*describe)(lv_obj_t *obj, cJSON *out);
    const char *const *props;  /**< Widget-specific keys, NULL-terminated. */
} ue_widget_t;

/* Registry: each family file returns its compiled-in widgets. */
size_t ue_widgets_basic(const ue_widget_t **out);
size_t ue_widgets_value(const ue_widget_t **out);
const ue_widget_t *ue_widget_find(const char *type);
void ue_widget_types(char *buf, size_t len);  /**< Comma-separated list for errors. */

/* Messages */
void ue_warn(ue_ctx_t *ctx, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void ue_fail(ue_ctx_t *ctx, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/* Meta / ids */
/** Engine data of @p obj, or NULL for objects not created by the engine. */
ue_meta_t *ue_meta(lv_obj_t *obj);
/** Finds a widget by id on the LLM screen ("", NULL or "root" = the root). */
lv_obj_t *ue_find(const char *id);
/** Keeps @p p alive for the widget's lifetime (replacing slot @p slot). */
void ue_own(lv_obj_t *obj, int slot, void *p, void (*free_fn)(void *));

/* Common properties (ue_props.c) */
extern const char *const UE_COMMON_PROPS[];
void ue_apply_common(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx);
bool ue_is_common_prop(const char *key);
bool ue_parse_size(const cJSON *v, int32_t *out);
bool ue_landscape(void);

/* Styles, values (ue_style.c) */
extern const char *const UE_STYLE_SELECTORS[];
void ue_apply_style_obj(lv_obj_t *obj, const cJSON *style, lv_style_selector_t sel, ue_ctx_t *ctx);
void ue_apply_styles(lv_obj_t *obj, const cJSON *styles, ue_ctx_t *ctx);
bool ue_parse_color(const cJSON *v, lv_color_t *out);
bool ue_parse_opa(const cJSON *v, lv_opa_t *out);
const lv_font_t *ue_font_nearest(int size);
cJSON *ue_style_names(void);
cJSON *ue_font_sizes(void);
cJSON *ue_symbol_names(void);
/** Expands "{wifi}"-style symbols; returns lv_malloc'd text or NULL if unchanged. */
char *ue_text_expand(const char *s);
/** Sets text through @p setter with symbols expanded. */
void ue_set_text(lv_obj_t *obj, const char *s, void (*setter)(lv_obj_t *, const char *));

/** Looks up an enum value by name; false (and a warning) if unknown. */
typedef struct {
    const char *name;
    int value;
} ue_enum_t;
bool ue_enum(const cJSON *v, const ue_enum_t *tbl, int *out, ue_ctx_t *ctx, const char *key);

/* JSON helpers */
static inline const cJSON *ue_get(const cJSON *node, const char *key)
{
    return cJSON_GetObjectItemCaseSensitive(node, key);
}
bool ue_get_int(const cJSON *node, const char *key, int32_t *out, ue_ctx_t *ctx);
bool ue_get_bool(const cJSON *node, const char *key, bool *out, ue_ctx_t *ctx);
const char *ue_get_str(const cJSON *node, const char *key, ue_ctx_t *ctx);
