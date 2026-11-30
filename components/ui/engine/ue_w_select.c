/**
 * @file ue_w_select.c
 * @brief Selection widgets for the UI engine: dropdown, roller, list, menu, calendar.
 */
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "ue_internal.h"

static const char *TAG = "ue_select";

/* ---- dropdown ----------------------------------------------------------- */

#if LV_USE_DROPDOWN
static const ue_enum_t DD_DIRS[] = {
    {"bottom", LV_DIR_BOTTOM}, {"top", LV_DIR_TOP}, {"left", LV_DIR_LEFT},
    {"right", LV_DIR_RIGHT}, {NULL, 0},
};

static lv_obj_t *dropdown_create(lv_obj_t *parent)
{
    return lv_dropdown_create(parent);
}

static void dropdown_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *j;
    int e;
    int32_t v;
    if ((j = ue_get(node, "options"))) {
        char *opts = ue_join_options(j, ctx, "options");
        if (opts) {
            lv_dropdown_set_options(obj, opts);  /* copies */
            lv_free(opts);
        }
    }
    if (ue_get_int(node, "selected", &v, ctx)) {
        uint32_t n = lv_dropdown_get_option_count(obj);
        if (v < 0 || (uint32_t)v >= n) {
            ue_warn(ctx, "'selected' %ld out of range (0..%lu)", (long)v,
                    (unsigned long)(n ? n - 1 : 0));
        } else {
            lv_dropdown_set_selected(obj, (uint32_t)v);
        }
    }
    if ((j = ue_get(node, "dir")) && ue_enum(j, DD_DIRS, &e, ctx, "dir")) {
        lv_dropdown_set_dir(obj, (lv_dir_t)e);
    }
    if ((j = ue_get(node, "text"))) {
        if (cJSON_IsNull(j) || (cJSON_IsString(j) && !j->valuestring[0])) {
            lv_dropdown_set_text(obj, NULL);
            ue_own(obj, UE_OWN_WIDGET, NULL, NULL);
        } else if (cJSON_IsString(j)) {
            char *t = ue_text_expand(j->valuestring);
            if (!t) {
                t = lv_strdup(j->valuestring);
            }
            lv_dropdown_set_text(obj, t);  /* keeps the pointer */
            ue_own(obj, UE_OWN_WIDGET, t, NULL);
        } else {
            ue_warn(ctx, "'text' must be a string or null");
        }
    }
}

static void dropdown_describe(lv_obj_t *obj, cJSON *out)
{
    char buf[64];
    lv_dropdown_get_selected_str(obj, buf, sizeof(buf));
    cJSON_AddNumberToObject(out, "selected", lv_dropdown_get_selected(obj));
    cJSON_AddStringToObject(out, "selected_text", buf);
    cJSON_AddNumberToObject(out, "option_count", lv_dropdown_get_option_count(obj));
    if (lv_dropdown_is_open(obj)) {
        cJSON_AddTrueToObject(out, "open");
    }
}

static bool dropdown_call(lv_obj_t *obj, const char *method, const cJSON *args, cJSON *out,
                          ue_ctx_t *ctx)
{
    (void)args;
    (void)out;
    (void)ctx;
    if (strcmp(method, "open") == 0) {
        lv_dropdown_open(obj);
    } else if (strcmp(method, "close") == 0) {
        lv_dropdown_close(obj);
    } else {
        return false;
    }
    return true;
}

static const char *const DROPDOWN_PROPS[] = {"options", "selected", "dir", "text", NULL};
static const char *const DROPDOWN_METHODS[] = {"open()", "close()", NULL};
#endif

/* ---- roller ------------------------------------------------------------- */

#if LV_USE_ROLLER
static const ue_enum_t ROLLER_MODES[] = {
    {"normal", LV_ROLLER_MODE_NORMAL}, {"infinite", LV_ROLLER_MODE_INFINITE}, {NULL, 0},
};

static lv_obj_t *roller_create(lv_obj_t *parent)
{
    return lv_roller_create(parent);
}

static void roller_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *j;
    int e = LV_ROLLER_MODE_NORMAL;
    int32_t v;
    bool mode_set = (j = ue_get(node, "mode")) && ue_enum(j, ROLLER_MODES, &e, ctx, "mode");
    if ((j = ue_get(node, "options"))) {
        char *opts = ue_join_options(j, ctx, "options");
        if (opts) {
            lv_roller_set_options(obj, opts, (lv_roller_mode_t)e);  /* copies */
            lv_free(opts);
        }
    } else if (mode_set) {
        ue_warn(ctx, "'mode' only applies together with 'options'");
    }
    if (ue_get_int(node, "visible_rows", &v, ctx)) {
        lv_roller_set_visible_row_count(obj, (uint32_t)(v < 1 ? 1 : v));
    }
    if (ue_get_int(node, "selected", &v, ctx)) {
        uint32_t n = lv_roller_get_option_count(obj);
        if (v < 0 || (uint32_t)v >= n) {
            ue_warn(ctx, "'selected' %ld out of range (0..%lu)", (long)v,
                    (unsigned long)(n ? n - 1 : 0));
        } else {
            lv_roller_set_selected(obj, (uint32_t)v, ue_get_anim(node, ctx));
        }
    }
}

static void roller_describe(lv_obj_t *obj, cJSON *out)
{
    char buf[64];
    lv_roller_get_selected_str(obj, buf, sizeof(buf));
    cJSON_AddNumberToObject(out, "selected", lv_roller_get_selected(obj));
    cJSON_AddStringToObject(out, "selected_text", buf);
    cJSON_AddNumberToObject(out, "option_count", lv_roller_get_option_count(obj));
}

static const char *const ROLLER_PROPS[] = {"options", "selected", "mode", "visible_rows",
                                           "anim", NULL};
#endif

/* ---- list --------------------------------------------------------------- */

#if LV_USE_LIST
/** Symbol/icon text ("{wifi}" or a raw symbol); lv_malloc'd or NULL. */
static char *icon_of(const cJSON *item)
{
    const char *s = cJSON_GetStringValue(ue_get(item, "icon"));
    if (!s || !s[0]) {
        return NULL;
    }
    char *t = ue_text_expand(s);
    return t ? t : lv_strdup(s);
}

static void list_item_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const char *s = ue_get_str(node, "text", ctx);
    if (!s) {
        return;
    }
    if (lv_obj_check_type(obj, &lv_list_text_class)) {
        ue_set_text(obj, s, lv_label_set_text);
        return;
    }
    char *t = ue_text_expand(s);
    lv_list_set_button_text(lv_obj_get_parent(obj), obj, t ? t : s);  /* copies */
    lv_free(t);
}

static const char *const LIST_ITEM_PROPS[] = {"text", "icon", "section", NULL};
static const ue_widget_t LIST_ITEM = {
    .type = "list_item",
    .desc = "List entry: string = button text; {text, icon:\"{wifi}\"} = button; "
            "{text, section:true} = section header.",
    .apply = list_item_apply,
    .props = LIST_ITEM_PROPS,
};

static lv_obj_t *list_create(lv_obj_t *parent)
{
    return lv_list_create(parent);
}

static lv_obj_t *list_slot(lv_obj_t *obj, int index, const cJSON *item, ue_ctx_t *ctx)
{
    (void)index;
    const char *text = cJSON_IsString(item) ? item->valuestring
                                            : cJSON_GetStringValue(ue_get(item, "text"));
    char *t = text ? ue_text_expand(text) : NULL;
    const char *txt = t ? t : text;
    lv_obj_t *o;
    if (cJSON_IsTrue(ue_get(item, "section"))) {
        o = lv_list_add_text(obj, txt);
    } else {
        char *icon = icon_of(item);
        o = lv_list_add_button(obj, icon, txt);  /* image/label copy their sources */
        lv_free(icon);
    }
    lv_free(t);
    if (!o) {
        ue_fail(ctx, "out of memory");
    }
    return o;
}
#endif

/* ---- menu --------------------------------------------------------------- */

#if LV_USE_MENU
static const ue_enum_t MENU_HEADER[] = {
    {"top_fixed", LV_MENU_HEADER_TOP_FIXED}, {"top_unfixed", LV_MENU_HEADER_TOP_UNFIXED},
    {"bottom_fixed", LV_MENU_HEADER_BOTTOM_FIXED}, {NULL, 0},
};

static void menu_page_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const char *s = ue_get_str(node, "title", ctx);
    if (s) {
        char *t = ue_text_expand(s);
        lv_menu_set_page_title(obj, t ? t : s);  /* copies */
        lv_free(t);
    }
}

static const char *const MENU_PAGE_PROPS[] = {"title", NULL};
static const ue_widget_t MENU_PAGE = {
    .type = "menu_page",
    .desc = "Menu page: string = title; {title, id, children} (children stack vertically). "
            "Give it an id to use in root_page/sidebar_page/links/set_page.",
    .apply = menu_page_apply,
    .props = MENU_PAGE_PROPS,
};

static lv_obj_t *menu_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_menu_create(parent);
    lv_obj_set_size(o, lv_pct(100), lv_pct(100));
    return o;
}

static lv_obj_t *menu_slot(lv_obj_t *obj, int index, const cJSON *item, ue_ctx_t *ctx)
{
    (void)index;
    const char *title = cJSON_IsString(item) ? item->valuestring
                                             : cJSON_GetStringValue(ue_get(item, "title"));
    char *t = title ? ue_text_expand(title) : NULL;
    lv_obj_t *page = lv_menu_page_create(obj, t ? t : title);
    lv_free(t);
    if (!page) {
        ue_fail(ctx, "out of memory");
    }
    return page;
}

/** Finds a menu page by id inside @p menu. */
static lv_obj_t *menu_page_by_id(lv_obj_t *menu, const char *id, ue_ctx_t *ctx,
                                 const char *key)
{
    lv_obj_t *p = ue_find_in(menu, id);
    if (!p || ue_type_of(p) != &MENU_PAGE) {
        ue_warn(ctx, "'%s': no menu page with id '%s' in this menu", key, id);
        return NULL;
    }
    return p;
}

static void menu_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *j;
    int e;
    bool b;
    if ((j = ue_get(node, "header")) && ue_enum(j, MENU_HEADER, &e, ctx, "header")) {
        lv_menu_set_mode_header(obj, (lv_menu_mode_header_t)e);
    }
    if (ue_get_bool(node, "root_back_button", &b, ctx)) {
        lv_menu_set_mode_root_back_button(obj, b ? LV_MENU_ROOT_BACK_BUTTON_ENABLED
                                                 : LV_MENU_ROOT_BACK_BUTTON_DISABLED);
    }
    /* Links first: they only wire clicks, pages are shown below. */
    const cJSON *links = ue_get(node, "links");
    if (links && !cJSON_IsArray(links)) {
        ue_warn(ctx, "'links' must be an array of {from, to}");
    }
    const cJSON *l;
    cJSON_ArrayForEach(l, (cJSON_IsArray(links) ? links : NULL)) {
        const char *from = cJSON_GetStringValue(ue_get(l, "from"));
        const char *to = cJSON_GetStringValue(ue_get(l, "to"));
        if (!from || !to) {
            ue_warn(ctx, "'links' items need string 'from' (widget id) and 'to' (page id)");
            continue;
        }
        lv_obj_t *src = ue_find_in(obj, from);
        lv_obj_t *page = menu_page_by_id(obj, to, ctx, "links");
        if (!src) {
            ue_warn(ctx, "'links': no widget '%s' in this menu", from);
        } else if (page) {
            lv_menu_set_load_page_event(obj, src, page);
            ESP_LOGD(TAG, "menu link %s -> %s", from, to);
        }
    }
    const char *s;
    if ((s = ue_get_str(node, "sidebar_page", ctx))) {
        lv_obj_t *p = s[0] ? menu_page_by_id(obj, s, ctx, "sidebar_page") : NULL;
        if (p || !s[0]) {
            lv_menu_set_sidebar_page(obj, p);
        }
    }
    if ((s = ue_get_str(node, "root_page", ctx))) {
        lv_obj_t *p = menu_page_by_id(obj, s, ctx, "root_page");
        if (p) {
            lv_menu_set_page(obj, p);
        }
    } else if (ue_get(node, "pages") && !lv_menu_get_cur_main_page(obj)) {
        /* Render without root_page: show the first page. */
        lv_obj_t *first = NULL;
        const cJSON *pg = cJSON_GetArrayItem(ue_get(node, "pages"), 0);
        const char *id = cJSON_GetStringValue(ue_get(pg, "id"));
        if (id) {
            first = ue_find_in(obj, id);
        }
        if (first) {
            lv_menu_set_page(obj, first);
        } else {
            ue_warn(ctx, "set 'root_page' (or give the first page an id) to show a page");
        }
    }
}

static void menu_describe(lv_obj_t *obj, cJSON *out)
{
    ue_meta_t *m = ue_meta(lv_menu_get_cur_main_page(obj));
    if (m && m->id[0]) {
        cJSON_AddStringToObject(out, "page", m->id);
    }
}

static bool menu_call(lv_obj_t *obj, const char *method, const cJSON *args, cJSON *out,
                      ue_ctx_t *ctx)
{
    (void)out;
    if (strcmp(method, "set_page") != 0) {
        return false;
    }
    const char *id = cJSON_GetStringValue(ue_get(args, "page"));
    lv_obj_t *p = id ? ue_find_in(obj, id) : NULL;
    if (!p || ue_type_of(p) != &MENU_PAGE) {
        ue_fail(ctx, "set_page needs 'page': the id of a page of this menu");
        return true;
    }
    lv_menu_set_page(obj, p);
    return true;
}

static const char *const MENU_PROPS[] = {"root_page", "sidebar_page", "links", "header",
                                         "root_back_button", NULL};
static const char *const MENU_METHODS[] = {"set_page(page)", NULL};
#endif

/* ---- calendar ----------------------------------------------------------- */

#if LV_USE_CALENDAR
/** Parses "YYYY-MM-DD" (or "YYYY-MM" with @p need_day false). */
static bool parse_date(const cJSON *v, lv_calendar_date_t *d, bool need_day)
{
    const char *s = cJSON_GetStringValue(v);
    unsigned y = 0, m = 0, day = 1;
    int n = s ? sscanf(s, "%u-%u-%u", &y, &m, &day) : 0;
    if (n < (need_day ? 3 : 2) || y < 1900 || y > 2099 || m < 1 || m > 12 || day < 1 ||
        day > 31) {
        return false;
    }
    d->year = (uint16_t)y;
    d->month = (uint8_t)m;
    d->day = (uint8_t)day;
    return true;
}

static lv_obj_t *calendar_create(lv_obj_t *parent)
{
    lv_obj_t *o = lv_calendar_create(parent);
    lv_obj_set_size(o, 300, 330);
    return o;
}

static void calendar_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *j;
    lv_calendar_date_t d;
    if ((j = ue_get(node, "today"))) {
        if (parse_date(j, &d, true)) {
            lv_calendar_set_today_date(obj, d.year, d.month, d.day);
        } else {
            ue_warn(ctx, "'today' must be \"YYYY-MM-DD\"");
        }
    }
    if ((j = ue_get(node, "shown"))) {
        if (parse_date(j, &d, false)) {
            lv_calendar_set_month_shown(obj, d.year, d.month);
        } else {
            ue_warn(ctx, "'shown' must be \"YYYY-MM\"");
        }
    } else if (ue_get(node, "today") && parse_date(ue_get(node, "today"), &d, true)) {
        lv_calendar_set_month_shown(obj, d.year, d.month);
    }
    if ((j = ue_get(node, "highlighted"))) {
        int n = cJSON_IsArray(j) ? cJSON_GetArraySize(j) : -1;
        lv_calendar_date_t *arr = n > 0 ? lv_malloc(sizeof(*arr) * (size_t)n) : NULL;
        int cnt = 0;
        const cJSON *it;
        cJSON_ArrayForEach(it, (n > 0 ? j : NULL)) {
            if (arr && parse_date(it, &arr[cnt], true)) {
                cnt++;
            } else {
                ue_warn(ctx, "'highlighted' items must be \"YYYY-MM-DD\"");
            }
        }
        if (n < 0) {
            ue_warn(ctx, "'highlighted' must be an array of \"YYYY-MM-DD\"");
        } else if (cnt == 0) {
            lv_free(arr);
            arr = NULL;
        }
        if (n >= 0) {
            /* LVGL keeps the pointer: set the new array before freeing the old one. */
            static lv_calendar_date_t none;
            lv_calendar_set_highlighted_dates(obj, arr ? arr : &none, (size_t)cnt);
            ue_own(obj, UE_OWN_WIDGET, arr, NULL);
        }
    }
    const char *h = ue_get_str(node, "header", ctx);
    if (h) {
        /* The bare calendar has one child (the day matrix); a header adds a second. */
        if (lv_obj_get_child_count(obj) > 1) {
            ue_warn(ctx, "'header' can only be set once (at render)");
        } else if (strcmp(h, "arrow") == 0) {
            lv_calendar_add_header_arrow(obj);
        } else if (strcmp(h, "dropdown") == 0) {
            lv_calendar_add_header_dropdown(obj);
        } else if (strcmp(h, "none") != 0) {
            ue_warn(ctx, "'header': invalid value '%s' (one of: arrow, dropdown, none)", h);
        }
    }
}

static void calendar_describe(lv_obj_t *obj, cJSON *out)
{
    char buf[16];
    const lv_calendar_date_t *t = lv_calendar_get_today_date(obj);
    snprintf(buf, sizeof(buf), "%04u-%02u-%02u", t->year, t->month, t->day);
    cJSON_AddStringToObject(out, "today", buf);
    const lv_calendar_date_t *s = lv_calendar_get_showed_date(obj);
    snprintf(buf, sizeof(buf), "%04u-%02u", s->year, s->month);
    cJSON_AddStringToObject(out, "shown", buf);
}

static const char *const CALENDAR_PROPS[] = {"today", "shown", "highlighted", "header", NULL};
#endif

/* ---- Registry ----------------------------------------------------------- */

static const ue_widget_t WIDGETS[] = {
#if LV_USE_DROPDOWN
    {.type = "dropdown",
     .desc = "Drop-down select: options[], selected (index), dir bottom|top|left|right, "
             "text (fixed caption instead of the selection; null clears).",
     .create = dropdown_create, .apply = dropdown_apply, .describe = dropdown_describe,
     .props = DROPDOWN_PROPS, .no_children = true, .call = dropdown_call,
     .methods = DROPDOWN_METHODS},
#endif
#if LV_USE_ROLLER
    {.type = "roller",
     .desc = "Scroll wheel picker: options[], selected, mode normal|infinite (with options), "
             "visible_rows, anim.",
     .create = roller_create, .apply = roller_apply, .describe = roller_describe,
     .props = ROLLER_PROPS, .no_children = true},
#endif
#if LV_USE_LIST
    {.type = "list",
     .desc = "Vertical list of buttons and section headers: items[] (see slots).",
     .create = list_create, .props = NULL, .slots = "items", .slot = list_slot,
     .slot_widget = &LIST_ITEM},
#endif
#if LV_USE_MENU
    {.type = "menu",
     .desc = "Multi-page menu with back navigation: pages[] (see slots), root_page (page id), "
             "sidebar_page, links [{from: widget id inside a page, to: page id}] make a widget "
             "open a page, header top_fixed|top_unfixed|bottom_fixed, root_back_button.",
     .create = menu_create, .apply = menu_apply, .describe = menu_describe,
     .props = MENU_PROPS, .slots = "pages", .slot = menu_slot, .slot_widget = &MENU_PAGE,
     .no_children = true, .call = menu_call, .methods = MENU_METHODS},
#endif
#if LV_USE_CALENDAR
    {.type = "calendar",
     .desc = "Month calendar: today \"YYYY-MM-DD\", shown \"YYYY-MM\" (default: today's month), "
             "highlighted [dates], header arrow|dropdown|none (render only).",
     .create = calendar_create, .apply = calendar_apply, .describe = calendar_describe,
     .props = CALENDAR_PROPS, .no_children = true},
#endif
};

size_t ue_widgets_select(const ue_widget_t **out)
{
    *out = WIDGETS;
    return sizeof(WIDGETS) / sizeof(WIDGETS[0]);
}
