#include <string.h>
#include "ue_internal.h"

#define RESPONSIVE_BYTES 16384
#define RESPONSIVE_STYLES 192

typedef struct {
    lv_style_prop_t prop;
    lv_style_selector_t selector;
    lv_style_value_t value;
    bool present;
} saved_style_t;

typedef struct {
    cJSON *base;
    cJSON *overrides[2];
    saved_style_t styles[RESPONSIVE_STYLES];
    unsigned count;
    lv_obj_flag_t flag_mask, flags;
    lv_state_t state_mask, state;
    uint32_t events;
    uint8_t auto_flow;
    bool restore_flow, restore_events;
} responsive_t;

typedef struct {
    responsive_t *saved;
    lv_obj_t *obj;
    ue_ctx_t *ctx;
} capture_t;

static bool json_size(const cJSON *json, unsigned depth, size_t *bytes)
{
    if (!json || depth > 16) {
        return false;
    }
    *bytes += 16 + (json->string ? strlen(json->string) : 0) +
              (cJSON_IsString(json) ? strlen(json->valuestring) : 0);
    if (*bytes > RESPONSIVE_BYTES) {
        return false;
    }
    const cJSON *item;
    cJSON_ArrayForEach(item, json) {
        if (!json_size(item, depth + 1, bytes)) {
            return false;
        }
    }
    return true;
}

static bool listed(const char *const *list, const char *name)
{
    for (; list && *list; list++) {
        if (!strcmp(*list, name)) {
            return true;
        }
    }
    return false;
}

static void ignore_style(void *user, lv_style_prop_t prop, lv_style_selector_t selector)
{
    (void)user;
    (void)prop;
    (void)selector;
}

bool ue_responsive_validate(const cJSON *node, const ue_widget_t *widget, ue_ctx_t *ctx)
{
    static const char *const FORBIDDEN[] = {
        "type", "id", "children", "portrait", "landscape", "src", "ref", "textarea", NULL,
    };
    size_t bytes = 0;
    const char *names[] = {"portrait", "landscape"};
    for (unsigned i = 0; i < 2; i++) {
        const cJSON *patch = ue_get(node, names[i]);
        if (!patch) {
            continue;
        }
        if (!widget || !cJSON_IsObject(patch)) {
            ue_fail(ctx, "'%s' must be a property object on a widget", names[i]);
            return false;
        }
        if (!json_size(patch, 0, &bytes)) {
            ue_fail(ctx, "orientation properties exceed 16 KB or 16 levels");
            return false;
        }
        const cJSON *item;
        cJSON_ArrayForEach(item, patch) {
            const char *key = item->string;
            bool canvas_size = !strcmp(widget->type, "canvas") &&
                (!strcmp(key, "w") || !strcmp(key, "h") ||
                 !strcmp(key, "format") || !strcmp(key, "bg"));
            if (listed(FORBIDDEN, key) || canvas_size ||
                (!ue_is_common_prop(key) && !listed(widget->props, key))) {
                ue_fail(ctx, "'%s' cannot be an orientation override on %s", key, widget->type);
                return false;
            }
            if (!strcmp(widget->type, "canvas") &&
                (!strcmp(key, "style") || !strcmp(key, "styles"))) {
                const cJSON *style = item;
                if (!strcmp(key, "styles")) {
                    style = item->child;
                }
                do {
                    if (ue_get(style, "width") || ue_get(style, "height") ||
                        ue_get(style, "length")) {
                        ue_fail(ctx, "use canvas on_rotate or a responsive parent, not pixel-size overrides");
                        return false;
                    }
                    style = !strcmp(key, "styles") && style ? style->next : NULL;
                } while (style);
            }
        }
        if (!ue_style_visit(patch, ignore_style, NULL, ctx)) {
            return false;
        }
    }
    return true;
}

void ue_responsive_free(void *ptr)
{
    responsive_t *saved = ptr;
    if (saved) {
        cJSON_Delete(saved->base);
        cJSON_Delete(saved->overrides[0]);
        cJSON_Delete(saved->overrides[1]);
        lv_free(saved);
    }
}

static void capture_style(void *user, lv_style_prop_t prop, lv_style_selector_t selector)
{
    capture_t *capture = user;
    responsive_t *saved = capture->saved;
    for (unsigned i = 0; i < saved->count; i++) {
        if (saved->styles[i].prop == prop && saved->styles[i].selector == selector) {
            return;
        }
    }
    if (saved->count == RESPONSIVE_STYLES) {
        ue_fail(capture->ctx, "too many orientation style properties (max %d)", RESPONSIVE_STYLES);
        return;
    }
    saved_style_t *item = &saved->styles[saved->count++];
    item->prop = prop;
    item->selector = selector;
    item->present = lv_obj_get_local_style_prop(capture->obj, prop, &item->value,
                                               selector) == LV_STYLE_RES_FOUND;
}

static cJSON *grid_array(const int32_t *values, ue_ctx_t *ctx)
{
    cJSON *array = cJSON_CreateArray();
    if (!array) {
        ue_fail(ctx, "out of memory");
        return NULL;
    }
    unsigned i = 0;
    for (; i < 256 && values[i] != LV_GRID_TEMPLATE_LAST; i++) {
        if (!cJSON_AddItemToArray(array, cJSON_CreateNumber(values[i]))) {
            cJSON_Delete(array);
            ue_fail(ctx, "out of memory");
            return NULL;
        }
    }
    if (values[i] != LV_GRID_TEMPLATE_LAST) {
        cJSON_Delete(array);
        ue_fail(ctx, "responsive grids support at most 256 tracks");
        return NULL;
    }
    return array;
}

static void capture_grid(capture_t *capture)
{
    if (ue_get(capture->saved->base, "grid")) {
        return;
    }
    const int32_t *cols = lv_obj_get_style_grid_column_dsc_array(capture->obj, LV_PART_MAIN);
    const int32_t *rows = lv_obj_get_style_grid_row_dsc_array(capture->obj, LV_PART_MAIN);
    if (cols && rows) {
        cJSON *grid = cJSON_AddObjectToObject(capture->saved->base, "grid");
        if (!grid) {
            ue_fail(capture->ctx, "out of memory");
            return;
        }
        cJSON_AddItemToObject(grid, "cols", grid_array(cols, capture->ctx));
        cJSON_AddItemToObject(grid, "rows", grid_array(rows, capture->ctx));
    } else {
        capture_style(capture, LV_STYLE_GRID_COLUMN_DSC_ARRAY, 0);
        capture_style(capture, LV_STYLE_GRID_ROW_DSC_ARRAY, 0);
    }
}

static bool capture_common(capture_t *capture, const char *key)
{
    static const struct {
        const char *key;
        lv_style_prop_t props[6];
    } PROPS[] = {
        {"x", {LV_STYLE_X}}, {"y", {LV_STYLE_Y}},
        {"w", {LV_STYLE_WIDTH}}, {"h", {LV_STYLE_HEIGHT}},
        {"min_w", {LV_STYLE_MIN_WIDTH}}, {"max_w", {LV_STYLE_MAX_WIDTH}},
        {"min_h", {LV_STYLE_MIN_HEIGHT}}, {"max_h", {LV_STYLE_MAX_HEIGHT}},
        {"align", {LV_STYLE_ALIGN}},
        {"layout", {LV_STYLE_LAYOUT, LV_STYLE_FLEX_FLOW}},
        {"flow", {LV_STYLE_LAYOUT, LV_STYLE_FLEX_FLOW}},
        {"gap", {LV_STYLE_PAD_ROW, LV_STYLE_PAD_COLUMN}},
        {"flex_align", {LV_STYLE_FLEX_MAIN_PLACE}},
        {"cross_align", {LV_STYLE_FLEX_CROSS_PLACE}},
        {"track_align", {LV_STYLE_FLEX_TRACK_PLACE}}, {"flex_grow", {LV_STYLE_FLEX_GROW}},
        {"grid", {LV_STYLE_LAYOUT}},
        {"cell", {LV_STYLE_GRID_CELL_COLUMN_POS, LV_STYLE_GRID_CELL_COLUMN_SPAN,
                  LV_STYLE_GRID_CELL_X_ALIGN, LV_STYLE_GRID_CELL_ROW_POS,
                  LV_STYLE_GRID_CELL_ROW_SPAN, LV_STYLE_GRID_CELL_Y_ALIGN}},
    };
    static const struct { const char *key; lv_obj_flag_t flag; } FLAGS[] = {
        {"hidden", LV_OBJ_FLAG_HIDDEN}, {"clickable", LV_OBJ_FLAG_CLICKABLE},
        {"scrollable", LV_OBJ_FLAG_SCROLLABLE},
    };
    responsive_t *saved = capture->saved;
    for (unsigned i = 0; i < sizeof(PROPS) / sizeof(PROPS[0]); i++) {
        if (!strcmp(key, PROPS[i].key)) {
            for (unsigned j = 0; j < 6 && PROPS[i].props[j]; j++) {
                capture_style(capture, PROPS[i].props[j], 0);
            }
        }
    }
    for (unsigned i = 0; i < sizeof(FLAGS) / sizeof(FLAGS[0]); i++) {
        if (!strcmp(key, FLAGS[i].key)) {
            saved->flag_mask |= FLAGS[i].flag;
        }
    }
    if (!strcmp(key, "flow") || !strcmp(key, "layout") || !strcmp(key, "grid")) {
        saved->restore_flow = true;
    }
    if (!strcmp(key, "grid")) {
        capture_grid(capture);
    } else if (!strcmp(key, "events")) {
        saved->restore_events = true;
        saved->flag_mask |= LV_OBJ_FLAG_CLICKABLE;
    } else if (!strcmp(key, "checked")) {
        saved->state_mask |= LV_STATE_CHECKED;
    } else if (!strcmp(key, "disabled")) {
        saved->state_mask |= LV_STATE_DISABLED;
    } else if (!strcmp(key, "state")) {
        saved->state_mask |= LV_STATE_CHECKED | LV_STATE_DISABLED | LV_STATE_FOCUSED;
    }
    /* Scrollbar mode is not a style property. */
    return ue_is_common_prop(key) && strcmp(key, "scrollbar");
}

static void restore(lv_obj_t *obj, responsive_t *saved, ue_ctx_t *ctx)
{
    ue_apply_node_plain(obj, saved->base, ctx);
    for (unsigned i = 0; i < saved->count; i++) {
        saved_style_t *item = &saved->styles[i];
        if (item->present) {
            lv_obj_set_local_style_prop(obj, item->prop, item->value, item->selector);
        } else {
            lv_obj_remove_local_style_prop(obj, item->prop, item->selector);
        }
    }
    lv_obj_remove_flag(obj, saved->flag_mask & ~saved->flags);
    lv_obj_add_flag(obj, saved->flags);
    lv_obj_remove_state(obj, saved->state_mask & ~saved->state);
    lv_obj_add_state(obj, saved->state);
    if (saved->restore_flow) {
        ue_meta(obj)->auto_flow = saved->auto_flow;
    }
    if (saved->restore_events) {
        ue_meta(obj)->events = saved->events;
    }
}

static void apply_override(lv_obj_t *obj, responsive_t *saved, ue_ctx_t *ctx)
{
    const cJSON *patch = saved->overrides[ue_landscape() ? 1 : 0];
    if (patch && patch->child) {
        ue_apply_node_plain(obj, patch, ctx);
    }
}

void ue_responsive_rotate(lv_obj_t *obj, ue_ctx_t *ctx)
{
    responsive_t *saved = ue_meta(obj)->responsive;
    restore(obj, saved, ctx);
    if (!ctx->failed) {
        apply_override(obj, saved, ctx);
    }
}

void ue_responsive_update(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    ue_meta_t *meta = ue_meta(obj);
    responsive_t *old = meta ? meta->responsive : NULL;
    const cJSON *portrait = ue_get(node, "portrait"), *landscape = ue_get(node, "landscape");
    if (!old && !portrait && !landscape) {
        ue_apply_node_plain(obj, node, ctx);
        return;
    }
    if (!ue_responsive_validate(node, meta ? meta->w : NULL, ctx)) {
        return;
    }
    responsive_t *saved = lv_zalloc(sizeof(*saved));
    if (!saved) {
        ue_fail(ctx, "out of memory for orientation properties");
        return;
    }
    saved->base = cJSON_CreateObject();
    const cJSON *patches[] = {
        portrait ? portrait : old ? old->overrides[0] : NULL,
        landscape ? landscape : old ? old->overrides[1] : NULL,
    };
    size_t bytes = 0;
    for (unsigned i = 0; i < 2; i++) {
        if (patches[i]) {
            if (!json_size(patches[i], 0, &bytes) ||
                !(saved->overrides[i] = cJSON_Duplicate(patches[i], true))) {
                ue_fail(ctx, "orientation properties exceed 16 KB or memory is exhausted");
            }
        }
    }
    if (!saved->base || ctx->failed) {
        if (!ctx->failed) {
            ue_fail(ctx, "out of memory");
        }
        ue_responsive_free(saved);
        return;
    }
    if (old) {
        restore(obj, old, ctx);
    }
    if (!ctx->failed) {
        ue_apply_node_plain(obj, node, ctx);
    }
    cJSON *description = cJSON_CreateObject();
    if (!description) {
        ue_fail(ctx, "out of memory");
    } else if (meta->w->describe) {
        meta->w->describe(obj, description);
    }
    capture_t capture = {.saved = saved, .obj = obj, .ctx = ctx};
    for (unsigned i = 0; i < 2 && !ctx->failed; i++) {
        const cJSON *item;
        cJSON_ArrayForEach(item, saved->overrides[i]) {
            const char *key = item->string;
            if (capture_common(&capture, key) || ue_get(saved->base, key)) {
                continue;
            }
            const cJSON *base = ue_get(node, key);
            if (!base && old) {
                base = ue_get(old->base, key);
            }
            if (!base) {
                base = ue_get(description, key);
            }
            cJSON *value = NULL;
            if (!strcmp(key, "scrollbar")) {
                static const char *const modes[] = {"off", "on", "active", "auto"};
                value = cJSON_CreateString(modes[lv_obj_get_scrollbar_mode(obj)]);
            } else if (base) {
                value = cJSON_Duplicate(base, true);
            }
            if (!value || !cJSON_AddItemToObject(saved->base, key, value)) {
                cJSON_Delete(value);
                ue_fail(ctx, "orientation override '%s' needs an explicit base value", key);
                break;
            }
        }
        ue_style_visit(saved->overrides[i], capture_style, &capture, ctx);
    }
    saved->events = meta->events;
    saved->auto_flow = meta->auto_flow;
    saved->state = lv_obj_get_state(obj) & saved->state_mask;
    for (unsigned bit = 0; bit < sizeof(lv_obj_flag_t) * 8; bit++) {
        lv_obj_flag_t flag = (lv_obj_flag_t)(UINT64_C(1) << bit);
        if ((saved->flag_mask & flag) && lv_obj_has_flag(obj, flag)) {
            saved->flags |= flag;
        }
    }
    cJSON_Delete(description);
    if (!json_size(saved->base, 0, &bytes)) {
        ue_fail(ctx, "retained orientation properties exceed 16 KB");
    }
    if (ctx->failed) {
        if (old) {
            apply_override(obj, old, ctx);
        }
        ue_responsive_free(saved);
        return;
    }
    bool empty = (!saved->overrides[0] || !saved->overrides[0]->child) &&
                 (!saved->overrides[1] || !saved->overrides[1]->child);
    meta->responsive = empty ? NULL : saved;
    ue_responsive_free(old);
    if (empty) {
        ue_responsive_free(saved);
    } else {
        apply_override(obj, saved, ctx);
    }
}
