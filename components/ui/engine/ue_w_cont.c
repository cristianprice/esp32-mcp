/**
 * @file ue_w_cont.c
 * @brief Container widgets for the UI engine: tabview, tileview, win, msgbox.
 *
 * Their sub-objects (tabs, tiles, header/footer buttons) are "slots": created from a
 * render-only array, addressable by id, and hosting their own children.
 */
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "ue_internal.h"

static const char *TAG = "ue_cont";

/** Text of a slot item: the string itself or item[key]; symbols expanded (lv_malloc'd). */
static char *item_text(const cJSON *item, const char *key)
{
    const char *s = cJSON_IsString(item) ? item->valuestring
                                         : cJSON_GetStringValue(ue_get(item, key));
    if (!s) {
        return NULL;
    }
    char *t = ue_text_expand(s);
    return t ? t : lv_strdup(s);
}

/** Sets the text of the first label child of @p btn (footer/list buttons). */
static void button_label_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const char *s = ue_get_str(node, "text", ctx);
    lv_obj_t *label = lv_obj_get_child_by_type(obj, 0, &lv_label_class);
    if (s && label) {
        ue_set_text(label, s, lv_label_set_text);
    }
}

/* ---- tabview ------------------------------------------------------------ */

#if LV_USE_TABVIEW
static const ue_enum_t BAR_POS[] = {
    {"top", LV_DIR_TOP}, {"bottom", LV_DIR_BOTTOM}, {"left", LV_DIR_LEFT},
    {"right", LV_DIR_RIGHT}, {NULL, 0},
};

static void tab_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const char *s = ue_get_str(node, "title", ctx);
    if (s) {
        lv_obj_t *tv = lv_obj_get_parent(lv_obj_get_parent(obj));
        char *t = ue_text_expand(s);
        lv_tabview_rename_tab(tv, (uint32_t)lv_obj_get_index(obj), t ? t : s);  /* copies */
        lv_free(t);
    }
}

static const char *const TAB_PROPS[] = {"title", NULL};
static const ue_widget_t TAB = {
    .type = "tab",
    .desc = "Tab page: string = title; {title, id, children} (a scrollable page; "
            "render into it with parent = the tab id).",
    .apply = tab_apply,
    .props = TAB_PROPS,
};

static lv_obj_t *tabview_create(lv_obj_t *parent)
{
    return lv_tabview_create(parent);
}

static lv_obj_t *tabview_slot(lv_obj_t *obj, int index, const cJSON *item, ue_ctx_t *ctx)
{
    char *t = item_text(item, "title");
    char def[16];
    snprintf(def, sizeof(def), "Tab %d", index + 1);
    lv_obj_t *page = lv_tabview_add_tab(obj, t ? t : def);
    lv_free(t);
    if (!page) {
        ue_fail(ctx, "out of memory");
    }
    return page;
}

static void set_active(lv_obj_t *obj, int32_t idx, lv_anim_enable_t anim, ue_ctx_t *ctx,
                       bool fail)
{
    uint32_t n = lv_tabview_get_tab_count(obj);
    if (idx < 0 || (uint32_t)idx >= n) {
        if (fail) {
            ue_fail(ctx, "tab index %ld out of range (0..%ld)", (long)idx, (long)n - 1);
        } else {
            ue_warn(ctx, "'active' %ld out of range (0..%ld)", (long)idx, (long)n - 1);
        }
        return;
    }
    lv_tabview_set_active(obj, (uint32_t)idx, anim);
}

static void tabview_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *j;
    int e;
    int32_t v;
    if ((j = ue_get(node, "bar_position")) && ue_enum(j, BAR_POS, &e, ctx, "bar_position")) {
        lv_tabview_set_tab_bar_position(obj, (lv_dir_t)e);
    }
    if (ue_get_int(node, "bar_size", &v, ctx)) {
        lv_tabview_set_tab_bar_size(obj, v < 20 ? 20 : v);
    }
    if (ue_get_int(node, "active", &v, ctx)) {
        set_active(obj, v, ue_get_anim(node, ctx), ctx, false);
    } else if (ue_get(node, "tabs") && lv_tabview_get_tab_count(obj) > 0) {
        lv_tabview_set_active(obj, 0, LV_ANIM_OFF);  /* render: start on the first tab */
    }
}

static void tabview_describe(lv_obj_t *obj, cJSON *out)
{
    cJSON_AddNumberToObject(out, "active", lv_tabview_get_tab_active(obj));
    cJSON_AddNumberToObject(out, "tab_count", lv_tabview_get_tab_count(obj));
}

static bool tabview_call(lv_obj_t *obj, const char *method, const cJSON *args, cJSON *out,
                         ue_ctx_t *ctx)
{
    (void)out;
    if (strcmp(method, "set_active") != 0) {
        return false;
    }
    int32_t idx = -1;
    if (!ue_get_int(args, "index", &idx, ctx)) {
        ue_fail(ctx, "set_active needs 'index'");
        return true;
    }
    set_active(obj, idx, ue_get_anim(args, ctx), ctx, true);
    return true;
}

static const char *const TABVIEW_PROPS[] = {"active", "bar_position", "bar_size", "anim",
                                            NULL};
static const char *const TABVIEW_METHODS[] = {"set_active(index, anim=false)", NULL};
#endif

/* ---- tileview ----------------------------------------------------------- */

#if LV_USE_TILEVIEW
static const ue_enum_t DIRS[] = {
    {"none", LV_DIR_NONE}, {"left", LV_DIR_LEFT}, {"right", LV_DIR_RIGHT},
    {"top", LV_DIR_TOP}, {"bottom", LV_DIR_BOTTOM}, {"horizontal", LV_DIR_HOR},
    {"vertical", LV_DIR_VER}, {"all", LV_DIR_ALL}, {NULL, 0},
};

/** "left|right" or ["left", "right"] -> lv_dir_t. */
static lv_dir_t parse_dirs(const cJSON *v, ue_ctx_t *ctx)
{
    int dir = 0, e;
    if (cJSON_IsArray(v)) {
        const cJSON *it;
        cJSON_ArrayForEach(it, v) {
            if (ue_enum(it, DIRS, &e, ctx, "dir")) {
                dir |= e;
            }
        }
        return (lv_dir_t)dir;
    }
    const char *s = cJSON_GetStringValue(v);
    char buf[64];
    strlcpy(buf, s ? s : "", sizeof(buf));
    char *save = NULL;
    for (char *tok = strtok_r(buf, "|, ", &save); tok; tok = strtok_r(NULL, "|, ", &save)) {
        cJSON *tmp = cJSON_CreateString(tok);
        if (ue_enum(tmp, DIRS, &e, ctx, "dir")) {
            dir |= e;
        }
        cJSON_Delete(tmp);
    }
    return (lv_dir_t)dir;
}

static const char *const TILE_PROPS[] = {"col", "row", "dir", NULL};
static const ue_widget_t TILE = {
    .type = "tile",
    .desc = "Tileview page (full size): {col, row (default: index, 0), dir: swipe directions "
            "\"left|right|top|bottom\", \"horizontal\", \"vertical\", \"all\" (default), id, "
            "children}.",
    .props = TILE_PROPS,
};

static lv_obj_t *tileview_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_tileview_create(parent);
    lv_obj_set_size(o, lv_pct(100), lv_pct(100));
    return o;
}

static lv_obj_t *tileview_slot(lv_obj_t *obj, int index, const cJSON *item, ue_ctx_t *ctx)
{
    int32_t col = index, row = 0;
    lv_dir_t dir = LV_DIR_ALL;
    if (cJSON_IsObject(item)) {
        ue_get_int(item, "col", &col, ctx);
        ue_get_int(item, "row", &row, ctx);
        if (ue_get(item, "dir")) {
            dir = parse_dirs(ue_get(item, "dir"), ctx);
        }
    }
    if (col < 0 || col > 255 || row < 0 || row > 255) {
        ue_warn(ctx, "'col'/'row' must be 0..255 (tile skipped)");
        return NULL;
    }
    lv_obj_t *t = lv_tileview_add_tile(obj, (uint8_t)col, (uint8_t)row, dir);
    if (!t) {
        ue_fail(ctx, "out of memory");
    }
    return t;
}

static bool tile_index(const cJSON *v, int32_t *col, int32_t *row)
{
    if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) != 2 ||
        !cJSON_IsNumber(cJSON_GetArrayItem(v, 0)) || !cJSON_IsNumber(cJSON_GetArrayItem(v, 1))) {
        return false;
    }
    *col = cJSON_GetArrayItem(v, 0)->valueint;
    *row = cJSON_GetArrayItem(v, 1)->valueint;
    return *col >= 0 && *row >= 0;
}

static void tileview_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *j = ue_get(node, "active");
    int32_t col, row;
    if (j && tile_index(j, &col, &row)) {
        lv_tileview_set_tile_by_index(obj, (uint32_t)col, (uint32_t)row,
                                      ue_get_anim(node, ctx));
    } else if (j) {
        ue_warn(ctx, "'active' must be [col, row]");
    }
}

static void tileview_describe(lv_obj_t *obj, cJSON *out)
{
    lv_obj_t *t = lv_tileview_get_tile_active(obj);
    if (!t) {
        return;
    }
    int32_t x = lv_obj_get_style_x(t, 0), y = lv_obj_get_style_y(t, 0);
    cJSON *a = cJSON_AddArrayToObject(out, "active");
    cJSON_AddItemToArray(a, cJSON_CreateNumber(LV_COORD_IS_PCT(x) ? LV_COORD_GET_PCT(x) / 100 : 0));
    cJSON_AddItemToArray(a, cJSON_CreateNumber(LV_COORD_IS_PCT(y) ? LV_COORD_GET_PCT(y) / 100 : 0));
    ue_meta_t *m = ue_meta(t);
    if (m && m->id[0]) {
        cJSON_AddStringToObject(out, "active_id", m->id);
    }
}

static bool tileview_call(lv_obj_t *obj, const char *method, const cJSON *args, cJSON *out,
                          ue_ctx_t *ctx)
{
    (void)out;
    if (strcmp(method, "set_tile") != 0) {
        return false;
    }
    int32_t col = -1, row = 0;
    const char *id = cJSON_GetStringValue(ue_get(args, "id"));
    if (id) {
        lv_obj_t *t = ue_find_in(obj, id);
        if (!t || ue_type_of(t) != &TILE) {
            ue_fail(ctx, "no tile '%s' in this tileview", id);
        } else {
            lv_tileview_set_tile(obj, t, ue_get_anim(args, ctx));
        }
        return true;
    }
    ue_get_int(args, "col", &col, ctx);
    ue_get_int(args, "row", &row, ctx);
    if (col < 0 || row < 0) {
        ue_fail(ctx, "set_tile needs 'id' or 'col' (and 'row')");
        return true;
    }
    lv_tileview_set_tile_by_index(obj, (uint32_t)col, (uint32_t)row, ue_get_anim(args, ctx));
    return true;
}

static const char *const TILEVIEW_PROPS[] = {"active", "anim", NULL};
static const char *const TILEVIEW_METHODS[] = {"set_tile(id | col, row=0, anim=false)", NULL};
#endif

/* ---- win ---------------------------------------------------------------- */

#if LV_USE_WIN
static const char *const WIN_BUTTON_PROPS[] = {"icon", "width", NULL};
static const ue_widget_t WIN_BUTTON = {
    .type = "win_button",
    .desc = "Window header button: string = icon (\"{close}\"); {icon, width (px, default "
            "40), id}.",
    .props = WIN_BUTTON_PROPS,
};

static lv_obj_t *win_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_win_create(parent);
    lv_obj_set_size(o, lv_pct(100), lv_pct(100));
    return o;
}

static lv_obj_t *win_slot(lv_obj_t *obj, int index, const cJSON *item, ue_ctx_t *ctx)
{
    (void)index;
    char *icon = item_text(item, "icon");
    int32_t w = 40;
    if (cJSON_IsObject(item)) {
        ue_get_int(item, "width", &w, ctx);
    }
    lv_obj_t *b = lv_win_add_button(obj, icon, w < 10 ? 10 : w);  /* image copies symbols */
    lv_free(icon);
    if (!b) {
        ue_fail(ctx, "out of memory");
    }
    return b;
}

static lv_obj_t *win_content(lv_obj_t *obj)
{
    return lv_win_get_content(obj);
}

static void win_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const char *s = ue_get_str(node, "title", ctx);
    if (!s) {
        return;
    }
    lv_obj_t *header = lv_win_get_header(obj);
    lv_obj_t *label = lv_obj_get_child_by_type(header, 0, &lv_label_class);
    if (!label) {
        label = lv_win_add_title(obj, "");
        lv_obj_move_to_index(label, 0);
    }
    ue_set_text(label, s, lv_label_set_text);
}

static void win_describe(lv_obj_t *obj, cJSON *out)
{
    lv_obj_t *label = lv_obj_get_child_by_type(lv_win_get_header(obj), 0, &lv_label_class);
    if (label) {
        cJSON_AddStringToObject(out, "title", lv_label_get_text(label));
    }
}

static const char *const WIN_PROPS[] = {"title", NULL};
#endif

/* ---- msgbox ------------------------------------------------------------- */

#if LV_USE_MSGBOX
static const char *const MSGBOX_BUTTON_PROPS[] = {"text", NULL};
static const ue_widget_t MSGBOX_BUTTON = {
    .type = "msgbox_button",
    .desc = "Message box footer button: string = text; {text, id} (give an id to read "
            "clicks later).",
    .apply = button_label_apply,
    .props = MSGBOX_BUTTON_PROPS,
};

static lv_obj_t *msgbox_create(lv_obj_t *parent)
{
    return lv_msgbox_create(parent);  /* in the parent, not modal */
}

static lv_obj_t *msgbox_slot(lv_obj_t *obj, int index, const cJSON *item, ue_ctx_t *ctx)
{
    (void)index;
    char *t = item_text(item, "text");
    lv_obj_t *b = lv_msgbox_add_footer_button(obj, t ? t : "OK");  /* label copies */
    lv_free(t);
    if (!b) {
        ue_fail(ctx, "out of memory");
    }
    return b;
}

static lv_obj_t *msgbox_content(lv_obj_t *obj)
{
    return lv_msgbox_get_content(obj);
}

/** The text label made by lv_msgbox_add_text (first engine-less label in the content). */
static lv_obj_t *msgbox_text_label(lv_obj_t *obj)
{
    lv_obj_t *c = lv_msgbox_get_content(obj);
    for (int32_t i = 0;; i++) {
        lv_obj_t *l = lv_obj_get_child_by_type(c, i, &lv_label_class);
        if (!l) {
            return NULL;
        }
        if (!ue_meta(l)) {
            return l;
        }
    }
}

static void msgbox_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const char *s;
    bool b;
    if ((s = ue_get_str(node, "title", ctx))) {
        char *t = ue_text_expand(s);
        lv_msgbox_add_title(obj, t ? t : s);  /* reuses the title label */
        lv_free(t);
    }
    if ((s = ue_get_str(node, "text", ctx))) {
        lv_obj_t *l = msgbox_text_label(obj);
        if (!l) {
            l = lv_msgbox_add_text(obj, "");
            lv_obj_move_to_index(l, 0);
        }
        ue_set_text(l, s, lv_label_set_text);
    }
    if (ue_get_bool(node, "close_button", &b, ctx)) {
        lv_obj_t *h = lv_msgbox_get_header(obj);
        bool has = h && lv_obj_get_child_count(h) > 1;  /* title + button(s) */
        if (b && !has) {
            lv_msgbox_add_close_button(obj);
        } else if (!b && has) {
            ue_warn(ctx, "'close_button' cannot be removed; render the msgbox again");
        }
    }
}

static void msgbox_describe(lv_obj_t *obj, cJSON *out)
{
    lv_obj_t *t = lv_msgbox_get_title(obj);
    if (t) {
        cJSON_AddStringToObject(out, "title", lv_label_get_text(t));
    }
    lv_obj_t *l = msgbox_text_label(obj);
    if (l) {
        cJSON_AddStringToObject(out, "text", lv_label_get_text(l));
    }
}

static bool msgbox_call(lv_obj_t *obj, const char *method, const cJSON *args, cJSON *out,
                        ue_ctx_t *ctx)
{
    (void)args;
    (void)out;
    (void)ctx;
    if (strcmp(method, "close") != 0) {
        return false;
    }
    ESP_LOGI(TAG, "msgbox close");
    lv_msgbox_close(obj);
    return true;
}

static const char *const MSGBOX_PROPS[] = {"title", "text", "close_button", NULL};
static const char *const MSGBOX_METHODS[] = {"close() - deletes the message box", NULL};
#endif

/* ---- Registry ----------------------------------------------------------- */

static const ue_widget_t WIDGETS[] = {
#if LV_USE_TABVIEW
    {.type = "tabview",
     .desc = "Tabs with swipeable pages: tabs[] (see slots), active (index), bar_position "
             "top|bottom|left|right, bar_size (px), anim. Fills its parent.",
     .create = tabview_create, .apply = tabview_apply, .describe = tabview_describe,
     .props = TABVIEW_PROPS, .slots = "tabs", .slot = tabview_slot, .slot_widget = &TAB,
     .no_children = true, .call = tabview_call, .methods = TABVIEW_METHODS},
#endif
#if LV_USE_TILEVIEW
    {.type = "tileview",
     .desc = "Swipeable grid of full-size pages: tiles[] (see slots), active [col,row], anim.",
     .create = tileview_create, .apply = tileview_apply, .describe = tileview_describe,
     .props = TILEVIEW_PROPS, .slots = "tiles", .slot = tileview_slot, .slot_widget = &TILE,
     .no_children = true, .call = tileview_call, .methods = TILEVIEW_METHODS},
#endif
#if LV_USE_WIN
    {.type = "win",
     .desc = "Window with a header (title, header_buttons[] - see slots) and a content area "
             "that holds the children. Fills its parent.",
     .create = win_create, .apply = win_apply, .describe = win_describe, .props = WIN_PROPS,
     .slots = "header_buttons", .slot = win_slot, .slot_widget = &WIN_BUTTON,
     .content = win_content},
#endif
#if LV_USE_MSGBOX
    {.type = "msgbox",
     .desc = "Message box (centered in its parent, not modal): title, text, close_button "
             "(render once), buttons[] footer (see slots); children go below the text.",
     .create = msgbox_create, .apply = msgbox_apply, .describe = msgbox_describe,
     .props = MSGBOX_PROPS, .slots = "buttons", .slot = msgbox_slot,
     .slot_widget = &MSGBOX_BUTTON, .content = msgbox_content, .call = msgbox_call,
     .methods = MSGBOX_METHODS},
#endif
};

size_t ue_widgets_cont(const ue_widget_t **out)
{
    *out = WIDGETS;
    return sizeof(WIDGETS) / sizeof(WIDGETS[0]);
}
