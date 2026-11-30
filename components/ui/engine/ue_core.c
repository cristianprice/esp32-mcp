/**
 * @file ue_core.c
 * @brief UI engine public API: LLM screen, ids, validation, render/update/tree.
 *
 * The LLM screen is created on first use and never deleted. Its content
 * area (below the toolbar) holds a transparent "root" object; ui_clear
 * replaces the root, so per-render state never accumulates.
 *
 * Render is validated completely (types, ids, limits) before anything is
 * changed, so a bad request leaves the screen untouched.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "board_api.h"
#include "sdkconfig.h"
#include "ue_internal.h"
#include "ue_gfx.h"
#include "ui_internal.h"
#include "ui_theme.h"
#include "ui_toolbar.h"

static const char *TAG = "ui_engine";

static lv_obj_t *s_scr;   /**< LLM screen. */
static lv_obj_t *s_root;  /**< Content root (id "root"), child of s_scr. */

/* ---- Registry ----------------------------------------------------------- */

typedef size_t (*family_fn_t)(const ue_widget_t **out);
static const family_fn_t FAMILIES[] = {ue_widgets_basic, ue_widgets_value, ue_widgets_select,
                                       ue_widgets_data,  ue_widgets_cont,  ue_widgets_misc,
                                       ue_widgets_gfx};
#define FAMILY_COUNT (sizeof(FAMILIES) / sizeof(FAMILIES[0]))

const ue_widget_t *ue_widget_find(const char *type)
{
    for (size_t f = 0; f < FAMILY_COUNT; f++) {
        const ue_widget_t *arr;
        size_t n = FAMILIES[f](&arr);
        for (size_t i = 0; i < n; i++) {
            if (strcmp(arr[i].type, type) == 0) {
                return &arr[i];
            }
        }
    }
    return NULL;
}

void ue_widget_types(char *buf, size_t len)
{
    size_t pos = 0;
    buf[0] = '\0';
    for (size_t f = 0; f < FAMILY_COUNT; f++) {
        const ue_widget_t *arr;
        size_t n = FAMILIES[f](&arr);
        for (size_t i = 0; i < n && pos < len; i++) {
            pos += snprintf(buf + pos, len - pos, "%s%s", pos ? ", " : "", arr[i].type);
        }
    }
}

/* ---- Messages ----------------------------------------------------------- */

#define MAX_WARNINGS 40

void ue_warn(ue_ctx_t *ctx, const char *fmt, ...)
{
    char msg[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    char full[300];
    snprintf(full, sizeof(full), "%s%s%s", ctx->path, ctx->path[0] ? ": " : "", msg);
    ESP_LOGW(TAG, "warning: %s", full);
    cJSON *arr = ctx->rep ? ctx->rep->warnings : NULL;
    if (arr && cJSON_GetArraySize(arr) < MAX_WARNINGS) {
        cJSON_AddItemToArray(arr, cJSON_CreateString(full));
    }
}

void ue_fail(ue_ctx_t *ctx, const char *fmt, ...)
{
    if (ctx->failed) {
        return;  /* keep the first error */
    }
    ctx->failed = true;
    char msg[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    snprintf(ctx->rep->error, sizeof(ctx->rep->error), "%s%s%s", ctx->path,
             ctx->path[0] ? ": " : "", msg);
    ESP_LOGW(TAG, "error: %s", ctx->rep->error);
}

/* ---- Meta and ids ------------------------------------------------------- */

static void meta_delete_cb(lv_event_t *e)
{
    ue_meta_t *m = lv_event_get_user_data(e);
    ue_responsive_free(m->responsive);
    for (int i = 0; i < UE_OWNED_MAX; i++) {
        if (m->owned[i].p) {
            if (m->owned[i].free_fn) {
                m->owned[i].free_fn(m->owned[i].p);
            } else {
                lv_free(m->owned[i].p);
            }
        }
    }
    m->magic = 0;
    lv_free(m);
}

ue_meta_t *ue_meta(lv_obj_t *obj)
{
    ue_meta_t *m = obj ? lv_obj_get_user_data(obj) : NULL;
    return (m && m->magic == UE_META_MAGIC) ? m : NULL;
}

void ue_own(lv_obj_t *obj, int slot, void *p, void (*free_fn)(void *))
{
    ue_meta_t *m = ue_meta(obj);
    if (!m) {
        /* Only the root has no meta; it never owns buffers (grid on root leaks). */
        ESP_LOGW(TAG, "ue_own on object without meta");
        return;
    }
    ue_owned_t *o = &m->owned[slot];
    if (o->p) {
        if (o->free_fn) {
            o->free_fn(o->p);
        } else {
            lv_free(o->p);
        }
    }
    o->p = p;
    o->free_fn = free_fn;
}

lv_obj_t *ue_find_in(lv_obj_t *parent, const char *id)
{
    uint32_t n = lv_obj_get_child_count(parent);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *c = lv_obj_get_child(parent, (int32_t)i);
        ue_meta_t *m = ue_meta(c);
        if (m && strcmp(m->id, id) == 0) {
            return c;
        }
        lv_obj_t *r = ue_find_in(c, id);
        if (r) {
            return r;
        }
    }
    return NULL;
}

lv_obj_t *ue_find(const char *id)
{
    if (!id || !id[0] || strcmp(id, "root") == 0) {
        return s_root;
    }
    return s_root ? ue_find_in(s_root, id) : NULL;
}

static bool is_descendant(lv_obj_t *obj, lv_obj_t *ancestor)
{
    for (lv_obj_t *p = lv_obj_get_parent(obj); p; p = lv_obj_get_parent(p)) {
        if (p == ancestor) {
            return true;
        }
    }
    return false;
}

/* ---- LLM screen --------------------------------------------------------- */

static void create_root(void)
{
    s_root = lv_obj_create(s_scr);
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, lv_pct(100), lv_pct(100));
    ue_events_screen_attach(s_root);
}

static void ensure_screen(void)
{
    if (s_scr) {
        return;
    }
    s_scr = ui_theme_screen_create();
    create_root();
    ESP_LOGI(TAG, "LLM screen created");
}

/** Shows the LLM screen; a non-home screen being left (Wi-Fi) is deleted. */
static void show_screen(void)
{
    lv_obj_t *act = lv_screen_active();
    if (act == s_scr) {
        return;
    }
    lv_screen_load(s_scr);
    if (act && act != ui_home_screen()) {
        lv_obj_delete(act);
    }
    ESP_LOGI(TAG, "switched to LLM screen");
}

bool ue_begin(ue_ctx_t *ctx, bool show)
{
    if (!ui_lock()) {
        ue_fail(ctx, "display busy");
        return false;
    }
    ensure_screen();
    if (show) {
        show_screen();
    }
    lv_obj_update_layout(s_scr);
    return true;
}

void ue_end(void)
{
    ui_unlock();
}

static void reflow(lv_obj_t *obj, ue_ctx_t *ctx)
{
    ue_meta_t *meta = ue_meta(obj);
    if (meta && meta->responsive) {
        ui_engine_report_t rep = {.warnings = ctx->rep->warnings};
        ue_ctx_t responsive_ctx = {.rep = &rep};
        snprintf(responsive_ctx.path, sizeof(responsive_ctx.path), "%s", meta->id);
        ue_responsive_rotate(obj, &responsive_ctx);
        if (responsive_ctx.failed) {
            ue_warn(ctx, "orientation override failed for '%s': %s", meta->id, rep.error);
        }
    }
    if (meta && meta->auto_flow) {
        lv_flex_flow_t flow = ue_landscape() ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN;
        if (meta->auto_flow == 2) {
            flow |= LV_FLEX_WRAP;
        }
        lv_obj_set_flex_flow(obj, flow);
    }
    lv_obj_update_layout(obj);
    if (meta && !strcmp(meta->w->type, "canvas")) {
        ui_engine_report_t rep = {0};
        ue_ctx_t canvas_ctx = {.rep = &rep};
        ue_canvas_rotate(obj, &canvas_ctx);
        if (canvas_ctx.failed) {
            ue_warn(ctx, "canvas '%s' kept its previous pixels: %s", meta->id, rep.error);
        }
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++) {
        reflow(lv_obj_get_child(obj, i), ctx);
    }
}

void ue_relayout(ue_ctx_t *ctx)
{
    if (s_scr) {
        reflow(s_scr, ctx);
        lv_obj_update_layout(s_scr);
    }
}

/* ---- Validation --------------------------------------------------------- */

typedef struct {
    const char **ids;
    int nids;
    int nodes;
    lv_obj_t *replaced;  /**< Parent whose children are replaced (ids inside may be reused). */
} vstate_t;

/**
 * Validates a node, or (with @p slot_of) a slot item of widget @p slot_of: string items
 * are always fine, object items have no "type" but may have an id and children.
 */
static void validate_node(const cJSON *node, int depth, const char *path, vstate_t *vs,
                          ue_ctx_t *ctx, const ue_widget_t *slot_of)
{
    snprintf(ctx->path, sizeof(ctx->path), "%s", path);
    if (slot_of && cJSON_IsString(node)) {
        return;
    }
    if (!cJSON_IsObject(node)) {
        ue_fail(ctx, slot_of ? "items of '%s' must be strings or objects"
                             : "node must be a JSON object%s",
                slot_of ? slot_of->slots : "");
        return;
    }
    if (++vs->nodes > CONFIG_UI_ENGINE_MAX_NODES) {
        ue_fail(ctx, "too many widgets in one call (max %d)", CONFIG_UI_ENGINE_MAX_NODES);
        return;
    }
    if (depth > CONFIG_UI_ENGINE_MAX_DEPTH) {
        ue_fail(ctx, "nesting deeper than %d levels", CONFIG_UI_ENGINE_MAX_DEPTH);
        return;
    }
    const ue_widget_t *w = NULL;
    if (!slot_of) {
        const char *type = cJSON_GetStringValue(ue_get(node, "type"));
        if (!type) {
            ue_fail(ctx, "missing \"type\"");
            return;
        }
        if (!(w = ue_widget_find(type))) {
            char types[600];
            ue_widget_types(types, sizeof(types));
            ue_fail(ctx, "unknown type '%s'. Available: %s", type, types);
            return;
        }
    }
    if (!ue_responsive_validate(node, slot_of ? slot_of->slot_widget : w, ctx)) {
        return;
    }
    const cJSON *idj = ue_get(node, "id");
    if (idj) {
        const char *id = cJSON_GetStringValue(idj);
        if (!id || !id[0] || strlen(id) >= UE_ID_MAX) {
            ue_fail(ctx, "\"id\" must be a non-empty string of at most %d chars", UE_ID_MAX - 1);
            return;
        }
        if (strcmp(id, "root") == 0) {
            ue_fail(ctx, "id \"root\" is reserved for the screen content area");
            return;
        }
        for (int i = 0; i < vs->nids; i++) {
            if (strcmp(vs->ids[i], id) == 0) {
                ue_fail(ctx, "duplicate id '%s' in this request", id);
                return;
            }
        }
        lv_obj_t *existing = ue_find(id);
        if (existing && !(vs->replaced && is_descendant(existing, vs->replaced))) {
            ue_fail(ctx, "id '%s' already exists; use ui_update or delete it first", id);
            return;
        }
        vs->ids[vs->nids++] = id;
    }
    const cJSON *children = ue_get(node, "children");
    if (children && !cJSON_IsArray(children)) {
        ue_fail(ctx, "\"children\" must be an array");
        return;
    }
    if (children && w && w->no_children) {
        ue_fail(ctx, "%s does not take \"children\"%s%s%s", w->type,
                w->slots ? "; use \"" : "", w->slots ? w->slots : "", w->slots ? "\"" : "");
        return;
    }
    int i = 0;
    const cJSON *c;
    cJSON_ArrayForEach(c, children) {
        char cp[96];
        snprintf(cp, sizeof(cp), "%s.children[%d]", path, i++);
        validate_node(c, depth + 1, cp, vs, ctx, NULL);
        if (ctx->failed) {
            return;
        }
    }
    const cJSON *items = (w && w->slots) ? ue_get(node, w->slots) : NULL;
    if (items && !cJSON_IsArray(items)) {
        snprintf(ctx->path, sizeof(ctx->path), "%s", path);
        ue_fail(ctx, "\"%s\" must be an array", w->slots);
        return;
    }
    i = 0;
    cJSON_ArrayForEach(c, items) {
        char cp[96];
        snprintf(cp, sizeof(cp), "%s.%s[%d]", path, w->slots, i++);
        validate_node(c, depth + 1, cp, vs, ctx, w);
        if (ctx->failed) {
            return;
        }
    }
}

/* ---- Creation ----------------------------------------------------------- */

static bool listed(const char *const *list, const char *key)
{
    for (; list && *list; list++) {
        if (strcmp(*list, key) == 0) {
            return true;
        }
    }
    return false;
}

/** Applies widget-specific and common keys, warning about unknown ones. */
void ue_apply_node_plain(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    ue_meta_t *m = ue_meta(obj);
    const ue_widget_t *w = m ? m->w : NULL;
    const cJSON *it;
    cJSON_ArrayForEach(it, node) {
        if (!ue_is_common_prop(it->string) && !(w && listed(w->props, it->string)) &&
            !(w && w->slots && strcmp(w->slots, it->string) == 0)) {
            ue_warn(ctx, "unknown property '%s' for %s (see ui_list_widgets)", it->string,
                    w ? w->type : "root");
        }
    }
    if (w && w->apply) {
        w->apply(obj, node, ctx);
    }
    if (!ctx->failed) {
        ue_apply_common(obj, node, ctx);
    }
}

static void apply_node(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    ue_responsive_update(obj, node, ctx);
}

/** Gives @p obj engine meta (type @p w, optional id); false if out of memory. */
static bool attach_meta(lv_obj_t *obj, const ue_widget_t *w, const char *id)
{
    ue_meta_t *m = lv_zalloc(sizeof(*m));
    if (!m) {
        return false;
    }
    m->magic = UE_META_MAGIC;
    m->w = w;
    if (id) {
        strlcpy(m->id, id, sizeof(m->id));
    }
    lv_obj_set_user_data(obj, m);
    lv_obj_add_event_cb(obj, meta_delete_cb, LV_EVENT_DELETE, m);
    ue_events_attach(obj);
    return true;
}

static lv_obj_t *create_node(lv_obj_t *parent, const cJSON *node, const char *path,
                             ue_ctx_t *ctx);

/** Creates the children of @p node inside @p cont; false on a fatal error. */
static bool create_children(lv_obj_t *cont, const cJSON *node, const char *path, ue_ctx_t *ctx)
{
    int i = 0;
    const cJSON *c;
    cJSON_ArrayForEach(c, ue_get(node, "children")) {
        char cp[96];
        snprintf(cp, sizeof(cp), "%s.children[%d]", path, i++);
        if (!create_node(cont, c, cp, ctx)) {
            return false;
        }
    }
    return true;
}

/** Creates the slot items (tabs, list items, ...) of @p obj; false on a fatal error. */
static bool create_slots(lv_obj_t *obj, const ue_widget_t *w, const cJSON *node,
                         const char *path, ue_ctx_t *ctx)
{
    const cJSON *items = (w->slots && w->slot) ? ue_get(node, w->slots) : NULL;
    int i = 0;
    const cJSON *it;
    cJSON_ArrayForEach(it, items) {
        char sp[96];
        snprintf(sp, sizeof(sp), "%s.%s[%d]", path, w->slots, i);
        const char *id = cJSON_GetStringValue(ue_get(it, "id"));
        snprintf(ctx->path, sizeof(ctx->path), "%s%s%s", sp, id ? "#" : "", id ? id : "");
        lv_obj_t *so = w->slot(obj, i++, it, ctx);
        if (!so) {
            if (ctx->failed) {
                return false;
            }
            continue;  /* the slot function warned */
        }
        if (!cJSON_IsObject(it)) {
            continue;
        }
        if (!attach_meta(so, w->slot_widget, id)) {
            ue_fail(ctx, "out of memory");
            return false;
        }
        apply_node(so, it, ctx);
        ctx->rep->created++;
        if (!create_children(so, it, sp, ctx)) {
            return false;
        }
    }
    return true;
}

static lv_obj_t *create_node(lv_obj_t *parent, const cJSON *node, const char *path,
                             ue_ctx_t *ctx)
{
    const ue_widget_t *w = ue_widget_find(cJSON_GetStringValue(ue_get(node, "type")));
    const char *id = cJSON_GetStringValue(ue_get(node, "id"));
    char self[96];
    if (id) {
        snprintf(self, sizeof(self), "%s#%s", path, id);
    } else {
        snprintf(self, sizeof(self), "%s(%s)", path, w->type);
    }
    snprintf(ctx->path, sizeof(ctx->path), "%s", self);
    lv_obj_t *obj = w->create(parent);
    if (!obj || !attach_meta(obj, w, id)) {
        if (obj) {
            lv_obj_delete(obj);
        }
        ue_fail(ctx, "out of memory creating %s", w->type);
        return NULL;
    }
    ctx->rep->created++;
    if (!create_slots(obj, w, node, path, ctx)) {
        return obj;
    }
    snprintf(ctx->path, sizeof(ctx->path), "%s", self);
    apply_node(obj, node, ctx);
    create_children(w->content ? w->content(obj) : obj, node, path, ctx);
    return obj;
}

/* ---- Public API --------------------------------------------------------- */

static void rep_reset(ui_engine_report_t *rep)
{
    rep->error[0] = '\0';
    rep->created = 0;
}

esp_err_t ui_engine_render(const cJSON *widgets, const char *parent_id, bool append,
                           ui_engine_report_t *rep)
{
    rep_reset(rep);
    ue_ctx_t ctx = {.rep = rep};
    bool is_array = cJSON_IsArray(widgets);
    if (!is_array && !cJSON_IsObject(widgets)) {
        ue_fail(&ctx, "\"widgets\" must be a widget object or an array of widgets");
        return ESP_ERR_INVALID_ARG;
    }
    int64_t t0 = esp_timer_get_time();
    if (!ui_lock()) {
        return ESP_ERR_TIMEOUT;
    }
    ensure_screen();
    esp_err_t err = ESP_OK;
    lv_obj_t *parent = ue_find(parent_id);
    const char **ids = lv_malloc(sizeof(char *) * CONFIG_UI_ENGINE_MAX_NODES);
    if (!parent) {
        ue_fail(&ctx, "parent '%s' not found", parent_id);
        err = ESP_ERR_NOT_FOUND;
    } else if (!ids) {
        ue_fail(&ctx, "out of memory");
        err = ESP_ERR_NO_MEM;
    } else if (ue_type_of(parent) && ue_type_of(parent)->no_children) {
        const ue_widget_t *pw = ue_type_of(parent);
        ue_fail(&ctx, "%s '%s' does not take children%s%s%s", pw->type, parent_id,
                pw->slots ? "; render it again with \"" : "", pw->slots ? pw->slots : "",
                pw->slots ? "\"" : "");
        err = ESP_ERR_INVALID_ARG;
    } else {
        if (ue_type_of(parent) && ue_type_of(parent)->content) {
            parent = ue_type_of(parent)->content(parent);
        }
        vstate_t vs = {.ids = ids, .replaced = append ? NULL : parent};
        if (is_array) {
            int i = 0;
            const cJSON *n;
            cJSON_ArrayForEach(n, widgets) {
                char p[24];
                snprintf(p, sizeof(p), "widgets[%d]", i++);
                validate_node(n, 1, p, &vs, &ctx, NULL);
                if (ctx.failed) {
                    break;
                }
            }
        } else {
            validate_node(widgets, 1, "widgets", &vs, &ctx, NULL);
        }
        if (ctx.failed) {
            err = ESP_ERR_INVALID_ARG;
        }
    }
    lv_free(ids);

    if (err == ESP_OK) {
        if (!append) {
            lv_obj_clean(parent);
        }
        if (is_array) {
            int i = 0;
            const cJSON *n;
            cJSON_ArrayForEach(n, widgets) {
                char p[24];
                snprintf(p, sizeof(p), "widgets[%d]", i++);
                lv_obj_t *obj = create_node(parent, n, p, &ctx);
                if (ctx.failed) {
                    if (obj) {
                        lv_obj_delete(obj);
                    }
                    err = ESP_ERR_NO_MEM;
                    break;
                }
            }
        } else {
            lv_obj_t *obj = create_node(parent, widgets, "widgets", &ctx);
            if (ctx.failed) {
                if (obj) {
                    lv_obj_delete(obj);
                }
                err = ESP_ERR_NO_MEM;
            }
        }
        show_screen();
    }
    ui_unlock();
    ESP_LOGI(TAG, "render into '%s' (%s): %d widgets, %d warnings, %s, %lld ms",
             parent_id && parent_id[0] ? parent_id : "root", append ? "append" : "replace",
             rep->created, rep->warnings ? cJSON_GetArraySize(rep->warnings) : 0,
             esp_err_to_name(err), (long long)((esp_timer_get_time() - t0) / 1000));
    return err;
}

esp_err_t ui_engine_update(const char *id, const cJSON *props, ui_engine_report_t *rep)
{
    rep_reset(rep);
    ue_ctx_t ctx = {.rep = rep};
    snprintf(ctx.path, sizeof(ctx.path), "%s", id ? id : "");
    if (!cJSON_IsObject(props)) {
        ue_fail(&ctx, "\"props\" must be an object");
        return ESP_ERR_INVALID_ARG;
    }
    if (!ui_lock()) {
        return ESP_ERR_TIMEOUT;
    }
    ensure_screen();
    esp_err_t err = ESP_OK;
    lv_obj_t *obj = ue_find(id);
    if (!obj) {
        ue_fail(&ctx, "no widget with id '%s' (see ui_get_tree)", id);
        err = ESP_ERR_NOT_FOUND;
    } else {
        static const char *const FIXED[] = {"type", "id", "children"};
        for (size_t i = 0; i < 3; i++) {
            if (ue_get(props, FIXED[i])) {
                ue_warn(&ctx, "'%s' cannot be changed by ui_update (ignored); use ui_render",
                        FIXED[i]);
            }
        }
        const ue_widget_t *w = ue_type_of(obj);
        if (w && w->slots && ue_get(props, w->slots)) {
            ue_warn(&ctx, "'%s' is render-only (ignored); render the %s again", w->slots,
                    w->type);
        }
        apply_node(obj, props, &ctx);
        if (ctx.failed) {
            err = ESP_FAIL;
        } else {
            rep->created = 1;
        }
        show_screen();
    }
    ui_unlock();
    ESP_LOGD(TAG, "update '%s': %s", id ? id : "", esp_err_to_name(err));
    return err;
}

esp_err_t ui_engine_delete(const char *id, ui_engine_report_t *rep)
{
    rep_reset(rep);
    ue_ctx_t ctx = {.rep = rep};
    if (!ui_lock()) {
        return ESP_ERR_TIMEOUT;
    }
    ensure_screen();
    esp_err_t err = ESP_OK;
    lv_obj_t *obj = ue_find(id);
    if (!obj) {
        ue_fail(&ctx, "no widget with id '%s'", id ? id : "");
        err = ESP_ERR_NOT_FOUND;
    } else if (obj == s_root) {
        ue_fail(&ctx, "the root cannot be deleted; use ui_clear");
        err = ESP_ERR_INVALID_ARG;
    } else if (ue_type_of(obj) && !ue_type_of(obj)->create) {
        ue_fail(&ctx, "'%s' is a %s, part of its parent widget; delete or re-render the parent",
                id, ue_type_of(obj)->type);
        err = ESP_ERR_INVALID_ARG;
    } else {
        lv_obj_delete(obj);
    }
    ui_unlock();
    ESP_LOGI(TAG, "delete '%s': %s", id ? id : "", esp_err_to_name(err));
    return err;
}

esp_err_t ui_engine_clear(const char *bg_color, ui_engine_report_t *rep)
{
    rep_reset(rep);
    ue_ctx_t ctx = {.rep = rep};
    lv_color_t color = ui_theme()->bg;
    if (bg_color) {
        cJSON *tmp = cJSON_CreateString(bg_color);
        bool ok = ue_parse_color(tmp, &color);
        cJSON_Delete(tmp);
        if (!ok) {
            ue_fail(&ctx, "invalid bg_color '%s' (use \"#RRGGBB\")", bg_color);
            return ESP_ERR_INVALID_ARG;
        }
    }
    if (!ui_lock()) {
        return ESP_ERR_TIMEOUT;
    }
    ensure_screen();
    lv_obj_delete(s_root);
    create_root();
    lv_obj_set_style_bg_color(s_scr, color, 0);
    show_screen();
    ui_unlock();
    ESP_LOGI(TAG, "clear (bg %s)", bg_color ? bg_color : "theme");
    return ESP_OK;
}

/* ---- Introspection ------------------------------------------------------ */

static void collect_children(lv_obj_t *obj, cJSON *arr);

static cJSON *describe(lv_obj_t *obj)
{
    ue_meta_t *m = ue_meta(obj);
    cJSON *o = cJSON_CreateObject();
    if (m) {
        if (m->id[0]) {
            cJSON_AddStringToObject(o, "id", m->id);
        }
        cJSON_AddStringToObject(o, "type", m->w->type);
    } else {
        cJSON_AddStringToObject(o, "id", "root");
    }
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    cJSON_AddNumberToObject(o, "x", a.x1);
    cJSON_AddNumberToObject(o, "y", a.y1);
    cJSON_AddNumberToObject(o, "w", lv_area_get_width(&a));
    cJSON_AddNumberToObject(o, "h", lv_area_get_height(&a));
    if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) {
        cJSON_AddTrueToObject(o, "hidden");
    }
    if (lv_obj_has_state(obj, LV_STATE_CHECKED)) {
        cJSON_AddTrueToObject(o, "checked");
    }
    if (lv_obj_has_state(obj, LV_STATE_DISABLED)) {
        cJSON_AddTrueToObject(o, "disabled");
    }
    if (m && m->w->describe) {
        m->w->describe(obj, o);
    }
    cJSON *children = cJSON_CreateArray();
    collect_children(obj, children);
    if (cJSON_GetArraySize(children) > 0) {
        cJSON_AddItemToObject(o, "children", children);
    } else {
        cJSON_Delete(children);
    }
    return o;
}

/** Adds engine widgets below @p obj, looking through LVGL-internal objects. */
static void collect_children(lv_obj_t *obj, cJSON *arr)
{
    uint32_t n = lv_obj_get_child_count(obj);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *c = lv_obj_get_child(obj, (int32_t)i);
        if (ue_meta(c)) {
            cJSON_AddItemToArray(arr, describe(c));
        } else {
            collect_children(c, arr);
        }
    }
}

cJSON *ui_engine_get_tree(const char *id, ui_engine_report_t *rep)
{
    rep_reset(rep);
    ue_ctx_t ctx = {.rep = rep};
    if (!ui_lock()) {
        snprintf(rep->error, sizeof(rep->error), "display busy");
        return NULL;
    }
    ensure_screen();
    cJSON *out = NULL;
    lv_obj_t *obj = ue_find(id);
    if (!obj) {
        ue_fail(&ctx, "no widget with id '%s'", id);
    } else {
        lv_obj_update_layout(s_scr);
        out = describe(obj);
    }
    ui_unlock();
    return out;
}

cJSON *ui_engine_display_info(void)
{
    cJSON *o = cJSON_CreateObject();
    if (!ui_lock()) {
        return o;
    }
    lv_display_t *d = lv_display_get_default();
    int32_t w = lv_display_get_horizontal_resolution(d);
    int32_t h = lv_display_get_vertical_resolution(d);
    int rot = (int)lv_display_get_rotation(d) * 90;
    int32_t top = ui_toolbar_height();
    ui_unlock();

    cJSON_AddNumberToObject(o, "width", w);
    cJSON_AddNumberToObject(o, "height", h);
    cJSON_AddNumberToObject(o, "rotation", rot);
    cJSON_AddNumberToObject(o, "brightness", board_backlight_get());
    cJSON_AddStringToObject(o, "orientation",
                            w > h ? "landscape" : (w < h ? "portrait" : "square"));
    cJSON *c = cJSON_AddObjectToObject(o, "content");
    cJSON_AddNumberToObject(c, "x", 0);
    cJSON_AddNumberToObject(c, "y", top);
    cJSON_AddNumberToObject(c, "w", w);
    cJSON_AddNumberToObject(c, "h", h - top);
    cJSON_AddNumberToObject(o, "color_depth", LV_COLOR_DEPTH);
    char ver[16];
    snprintf(ver, sizeof(ver), "%d.%d.%d", LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR,
             LVGL_VERSION_PATCH);
    cJSON_AddStringToObject(o, "lvgl", ver);
    return o;
}

static cJSON *str_array(const char *const *list)
{
    cJSON *a = cJSON_CreateArray();
    for (; list && *list; list++) {
        cJSON_AddItemToArray(a, cJSON_CreateString(*list));
    }
    return a;
}

cJSON *ui_engine_list_widgets(void)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddItemToObject(o, "graphics", ue_gfx_info());
    cJSON *ws = cJSON_AddArrayToObject(o, "widgets");
    for (size_t f = 0; f < FAMILY_COUNT; f++) {
        const ue_widget_t *arr;
        size_t n = FAMILIES[f](&arr);
        for (size_t i = 0; i < n; i++) {
            cJSON *w = cJSON_CreateObject();
            cJSON_AddStringToObject(w, "type", arr[i].type);
            cJSON_AddStringToObject(w, "description", arr[i].desc);
            cJSON_AddItemToObject(w, "props", str_array(arr[i].props));
            if (arr[i].slots) {
                cJSON *sl = cJSON_AddObjectToObject(w, "slots");
                cJSON_AddStringToObject(sl, "key", arr[i].slots);
                if (arr[i].slot_widget) {
                    cJSON_AddStringToObject(sl, "item_type", arr[i].slot_widget->type);
                    cJSON_AddStringToObject(sl, "item", arr[i].slot_widget->desc);
                    cJSON_AddItemToObject(sl, "item_props", str_array(arr[i].slot_widget->props));
                }
            }
            if (arr[i].no_children) {
                cJSON_AddFalseToObject(w, "children");
            }
            if (arr[i].methods) {
                cJSON_AddItemToObject(w, "methods", str_array(arr[i].methods));
            }
            cJSON_AddItemToArray(ws, w);
        }
    }
    cJSON_AddItemToObject(o, "common_props", str_array(UE_COMMON_PROPS));
    cJSON_AddItemToObject(o, "common_methods", str_array(UE_COMMON_METHODS));
    cJSON_AddItemToObject(o, "animate_props", str_array(UE_ANIM_PROPS));
    cJSON_AddItemToObject(o, "style_props", ue_style_names());
    cJSON_AddItemToObject(o, "style_selectors", str_array(UE_STYLE_SELECTORS));
    cJSON_AddItemToObject(o, "font_sizes", ue_font_sizes());
    cJSON_AddItemToObject(o, "symbols", ue_symbol_names());
    cJSON *notes = cJSON_AddObjectToObject(o, "notes");
    cJSON_AddStringToObject(notes, "sizes",
                            "x/y/w/h: pixels, \"N%\" of parent content, \"content\" (fit), "
                            "\"fill\" (=100%)");
    cJSON_AddStringToObject(notes, "colors", "\"#RRGGBB\", \"#RGB\" or a basic name (red, ...)");
    cJSON_AddStringToObject(notes, "symbols", "write {name} inside any text, e.g. \"{wifi} Online\"");
    cJSON_AddStringToObject(notes, "styles",
                            "\"style\" applies to the main part; \"styles\" maps selectors like "
                            "\"indicator\", \"knob:pressed\" or \"checked\" to style objects");
    cJSON_AddStringToObject(notes, "slots",
                            "\"slots\" items (tabs, list items, ...) are strings or objects with "
                            "item_props, common props, an id and children; render-only");
    cJSON_AddStringToObject(notes, "layout",
                            "\"layout\": row|column|row_wrap|column_wrap|grid|none; \"flow\": "
                            "\"auto\" picks row in landscape, column in portrait");
    cJSON_AddStringToObject(notes, "orientation_overrides",
                            "portrait/landscape are property objects applied over base properties. "
                            "ui_update replaces each supplied override object; {} removes it. "
                            "Styles/geometry/flags restore exactly, and unrelated live values stay. "
                            "Widget properties not exposed by ui_get_tree need an explicit base value. "
                            "No ids/children, image sources or textarea links in overrides. "
                            "For canvas pixel size use on_rotate or a responsive parent. "
                            "Retained properties: 16 KB budget, 192 style properties, depth 16.");
    cJSON_AddNumberToObject(o, "max_widgets_per_call", CONFIG_UI_ENGINE_MAX_NODES);
    cJSON_AddNumberToObject(o, "max_depth", CONFIG_UI_ENGINE_MAX_DEPTH);
    return o;
}
