/**
 * @file ue_style.c
 * @brief JSON style objects -> LVGL local style properties; colors, fonts, symbols.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ue_internal.h"

typedef enum {
    T_INT,
    T_COLOR,
    T_OPA,
    T_FONT,
    T_TEXT_ALIGN,
    T_GRAD_DIR,
    T_BORDER_SIDE,
    T_BOOL,
    T_TEXT_DECOR,
    T_RADIUS,
    T_SIZE,
} vtype_t;

typedef struct {
    const char *name;
    lv_style_prop_t prop;
    vtype_t type;
} style_def_t;

static const style_def_t STYLES[] = {
    {"width", LV_STYLE_WIDTH, T_SIZE},
    {"height", LV_STYLE_HEIGHT, T_SIZE},
    {"length", LV_STYLE_LENGTH, T_SIZE},
    {"radius", LV_STYLE_RADIUS, T_RADIUS},
    {"pad_top", LV_STYLE_PAD_TOP, T_INT},
    {"pad_bottom", LV_STYLE_PAD_BOTTOM, T_INT},
    {"pad_left", LV_STYLE_PAD_LEFT, T_INT},
    {"pad_right", LV_STYLE_PAD_RIGHT, T_INT},
    {"pad_row", LV_STYLE_PAD_ROW, T_INT},
    {"pad_column", LV_STYLE_PAD_COLUMN, T_INT},
    {"bg_color", LV_STYLE_BG_COLOR, T_COLOR},
    {"bg_opa", LV_STYLE_BG_OPA, T_OPA},
    {"bg_grad_color", LV_STYLE_BG_GRAD_COLOR, T_COLOR},
    {"bg_grad_dir", LV_STYLE_BG_GRAD_DIR, T_GRAD_DIR},
    {"bg_main_stop", LV_STYLE_BG_MAIN_STOP, T_INT},
    {"bg_grad_stop", LV_STYLE_BG_GRAD_STOP, T_INT},
    {"clip_corner", LV_STYLE_CLIP_CORNER, T_BOOL},
    {"border_width", LV_STYLE_BORDER_WIDTH, T_INT},
    {"border_color", LV_STYLE_BORDER_COLOR, T_COLOR},
    {"border_opa", LV_STYLE_BORDER_OPA, T_OPA},
    {"border_side", LV_STYLE_BORDER_SIDE, T_BORDER_SIDE},
    {"border_post", LV_STYLE_BORDER_POST, T_BOOL},
    {"outline_width", LV_STYLE_OUTLINE_WIDTH, T_INT},
    {"outline_color", LV_STYLE_OUTLINE_COLOR, T_COLOR},
    {"outline_opa", LV_STYLE_OUTLINE_OPA, T_OPA},
    {"outline_pad", LV_STYLE_OUTLINE_PAD, T_INT},
    {"shadow_width", LV_STYLE_SHADOW_WIDTH, T_INT},
    {"shadow_color", LV_STYLE_SHADOW_COLOR, T_COLOR},
    {"shadow_opa", LV_STYLE_SHADOW_OPA, T_OPA},
    {"shadow_offset_x", LV_STYLE_SHADOW_OFFSET_X, T_INT},
    {"shadow_offset_y", LV_STYLE_SHADOW_OFFSET_Y, T_INT},
    {"shadow_spread", LV_STYLE_SHADOW_SPREAD, T_INT},
    {"image_opa", LV_STYLE_IMAGE_OPA, T_OPA},
    {"image_recolor", LV_STYLE_IMAGE_RECOLOR, T_COLOR},
    {"image_recolor_opa", LV_STYLE_IMAGE_RECOLOR_OPA, T_OPA},
    {"line_width", LV_STYLE_LINE_WIDTH, T_INT},
    {"line_dash_width", LV_STYLE_LINE_DASH_WIDTH, T_INT},
    {"line_dash_gap", LV_STYLE_LINE_DASH_GAP, T_INT},
    {"line_rounded", LV_STYLE_LINE_ROUNDED, T_BOOL},
    {"line_color", LV_STYLE_LINE_COLOR, T_COLOR},
    {"line_opa", LV_STYLE_LINE_OPA, T_OPA},
    {"arc_width", LV_STYLE_ARC_WIDTH, T_INT},
    {"arc_rounded", LV_STYLE_ARC_ROUNDED, T_BOOL},
    {"arc_color", LV_STYLE_ARC_COLOR, T_COLOR},
    {"arc_opa", LV_STYLE_ARC_OPA, T_OPA},
    {"text_color", LV_STYLE_TEXT_COLOR, T_COLOR},
    {"text_opa", LV_STYLE_TEXT_OPA, T_OPA},
    {"text_font", LV_STYLE_TEXT_FONT, T_FONT},
    {"font_size", LV_STYLE_TEXT_FONT, T_FONT},
    {"text_letter_space", LV_STYLE_TEXT_LETTER_SPACE, T_INT},
    {"text_line_space", LV_STYLE_TEXT_LINE_SPACE, T_INT},
    {"text_decor", LV_STYLE_TEXT_DECOR, T_TEXT_DECOR},
    {"text_align", LV_STYLE_TEXT_ALIGN, T_TEXT_ALIGN},
    {"opa", LV_STYLE_OPA, T_OPA},
    {"transform_width", LV_STYLE_TRANSFORM_WIDTH, T_INT},
    {"transform_height", LV_STYLE_TRANSFORM_HEIGHT, T_INT},
    {"translate_x", LV_STYLE_TRANSLATE_X, T_INT},
    {"translate_y", LV_STYLE_TRANSLATE_Y, T_INT},
    {"transform_scale_x", LV_STYLE_TRANSFORM_SCALE_X, T_INT},
    {"transform_scale_y", LV_STYLE_TRANSFORM_SCALE_Y, T_INT},
    {"transform_rotation", LV_STYLE_TRANSFORM_ROTATION, T_INT},
    {"transform_pivot_x", LV_STYLE_TRANSFORM_PIVOT_X, T_INT},
    {"transform_pivot_y", LV_STYLE_TRANSFORM_PIVOT_Y, T_INT},
    {"recolor", LV_STYLE_RECOLOR, T_COLOR},
    {"recolor_opa", LV_STYLE_RECOLOR_OPA, T_OPA},
};
#define N_STYLES (sizeof(STYLES) / sizeof(STYLES[0]))

/* Shorthands that expand to several properties. */
static const struct {
    const char *name;
    lv_style_prop_t props[4];
    int n;
} MULTI[] = {
    {"pad_all", {LV_STYLE_PAD_TOP, LV_STYLE_PAD_BOTTOM, LV_STYLE_PAD_LEFT, LV_STYLE_PAD_RIGHT}, 4},
    {"pad_hor", {LV_STYLE_PAD_LEFT, LV_STYLE_PAD_RIGHT}, 2},
    {"pad_ver", {LV_STYLE_PAD_TOP, LV_STYLE_PAD_BOTTOM}, 2},
    {"pad_gap", {LV_STYLE_PAD_ROW, LV_STYLE_PAD_COLUMN}, 2},
};

static const ue_enum_t PARTS[] = {
    {"main", LV_PART_MAIN},           {"scrollbar", LV_PART_SCROLLBAR},
    {"indicator", LV_PART_INDICATOR}, {"knob", LV_PART_KNOB},
    {"selected", LV_PART_SELECTED},   {"items", LV_PART_ITEMS},
    {"cursor", LV_PART_CURSOR},       {NULL, 0},
};

static const ue_enum_t STATES[] = {
    {"default", LV_STATE_DEFAULT},   {"checked", LV_STATE_CHECKED},
    {"focused", LV_STATE_FOCUSED},   {"pressed", LV_STATE_PRESSED},
    {"disabled", LV_STATE_DISABLED}, {"edited", LV_STATE_EDITED},
    {"scrolled", LV_STATE_SCROLLED}, {NULL, 0},
};

const char *const UE_STYLE_SELECTORS[] = {
    "main", "indicator", "knob", "items", "selected", "cursor", "scrollbar",
    "<part>:checked", "<part>:pressed", "<part>:disabled", "<part>:focused",
    "<part>:edited", NULL,
};

static const ue_enum_t TEXT_ALIGNS[] = {
    {"auto", LV_TEXT_ALIGN_AUTO}, {"left", LV_TEXT_ALIGN_LEFT},
    {"center", LV_TEXT_ALIGN_CENTER}, {"right", LV_TEXT_ALIGN_RIGHT}, {NULL, 0},
};
static const ue_enum_t GRAD_DIRS[] = {
    {"none", LV_GRAD_DIR_NONE}, {"ver", LV_GRAD_DIR_VER}, {"hor", LV_GRAD_DIR_HOR}, {NULL, 0},
};
static const ue_enum_t BORDER_SIDES[] = {
    {"none", LV_BORDER_SIDE_NONE},     {"bottom", LV_BORDER_SIDE_BOTTOM},
    {"top", LV_BORDER_SIDE_TOP},       {"left", LV_BORDER_SIDE_LEFT},
    {"right", LV_BORDER_SIDE_RIGHT},   {"full", LV_BORDER_SIDE_FULL},
    {NULL, 0},
};
static const ue_enum_t TEXT_DECORS[] = {
    {"none", LV_TEXT_DECOR_NONE},
    {"underline", LV_TEXT_DECOR_UNDERLINE},
    {"strikethrough", LV_TEXT_DECOR_STRIKETHROUGH},
    {NULL, 0},
};

/* ---- Colors ------------------------------------------------------------- */

static const struct {
    const char *name;
    uint32_t rgb;
} COLORS[] = {
    {"black", 0x000000},  {"white", 0xFFFFFF},  {"red", 0xFF0000},   {"green", 0x00C000},
    {"blue", 0x0000FF},   {"yellow", 0xFFFF00}, {"cyan", 0x00FFFF},  {"magenta", 0xFF00FF},
    {"orange", 0xFF8C00}, {"purple", 0x800080}, {"gray", 0x808080},  {"grey", 0x808080},
    {"darkgray", 0x404040}, {"lightgray", 0xC0C0C0}, {"pink", 0xFFC0CB}, {"brown", 0x8B4513},
    {"lime", 0x00FF00},   {"navy", 0x000080},   {"teal", 0x008080},  {"transparent", 0x000000},
};

bool ue_parse_color(const cJSON *v, lv_color_t *out)
{
    if (cJSON_IsNumber(v)) {
        *out = lv_color_hex((uint32_t)v->valuedouble);
        return true;
    }
    const char *s = cJSON_GetStringValue(v);
    if (!s) {
        return false;
    }
    if (s[0] == '#' || (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))) {
        const char *h = s[0] == '#' ? s + 1 : s + 2;
        size_t n = strlen(h);
        for (size_t i = 0; i < n; i++) {
            if (!isxdigit((unsigned char)h[i])) {
                return false;
            }
        }
        uint32_t x = (uint32_t)strtoul(h, NULL, 16);
        if (n == 6) {
            *out = lv_color_hex(x);
            return true;
        }
        if (n == 3) {
            *out = lv_color_hex3(x);
            return true;
        }
        return false;
    }
    for (size_t i = 0; i < sizeof(COLORS) / sizeof(COLORS[0]); i++) {
        if (strcasecmp(COLORS[i].name, s) == 0) {
            *out = lv_color_hex(COLORS[i].rgb);
            return true;
        }
    }
    return false;
}

bool ue_parse_opa(const cJSON *v, lv_opa_t *out)
{
    if (cJSON_IsNumber(v)) {
        int n = (int)v->valuedouble;
        *out = (lv_opa_t)(n < 0 ? 0 : n > 255 ? 255 : n);
        return true;
    }
    const char *s = cJSON_GetStringValue(v);
    if (!s) {
        return false;
    }
    char *end;
    long n = strtol(s, &end, 10);
    if (end != s && *end == '%' && end[1] == '\0') {
        n = n < 0 ? 0 : n > 100 ? 100 : n;
        *out = (lv_opa_t)(n * 255 / 100);
        return true;
    }
    if (strcmp(s, "cover") == 0) {
        *out = LV_OPA_COVER;
        return true;
    }
    if (strcmp(s, "transp") == 0 || strcmp(s, "transparent") == 0) {
        *out = LV_OPA_TRANSP;
        return true;
    }
    return false;
}

/* ---- Fonts -------------------------------------------------------------- */

static const struct {
    int size;
    const lv_font_t *font;
} FONTS[] = {
#if LV_FONT_MONTSERRAT_8
    {8, &lv_font_montserrat_8},
#endif
#if LV_FONT_MONTSERRAT_10
    {10, &lv_font_montserrat_10},
#endif
#if LV_FONT_MONTSERRAT_12
    {12, &lv_font_montserrat_12},
#endif
#if LV_FONT_MONTSERRAT_14
    {14, &lv_font_montserrat_14},
#endif
#if LV_FONT_MONTSERRAT_16
    {16, &lv_font_montserrat_16},
#endif
#if LV_FONT_MONTSERRAT_18
    {18, &lv_font_montserrat_18},
#endif
#if LV_FONT_MONTSERRAT_20
    {20, &lv_font_montserrat_20},
#endif
#if LV_FONT_MONTSERRAT_22
    {22, &lv_font_montserrat_22},
#endif
#if LV_FONT_MONTSERRAT_24
    {24, &lv_font_montserrat_24},
#endif
#if LV_FONT_MONTSERRAT_26
    {26, &lv_font_montserrat_26},
#endif
#if LV_FONT_MONTSERRAT_28
    {28, &lv_font_montserrat_28},
#endif
#if LV_FONT_MONTSERRAT_30
    {30, &lv_font_montserrat_30},
#endif
#if LV_FONT_MONTSERRAT_32
    {32, &lv_font_montserrat_32},
#endif
#if LV_FONT_MONTSERRAT_36
    {36, &lv_font_montserrat_36},
#endif
#if LV_FONT_MONTSERRAT_40
    {40, &lv_font_montserrat_40},
#endif
#if LV_FONT_MONTSERRAT_48
    {48, &lv_font_montserrat_48},
#endif
};
#define N_FONTS (sizeof(FONTS) / sizeof(FONTS[0]))

const lv_font_t *ue_font_nearest(int size)
{
    const lv_font_t *best = LV_FONT_DEFAULT;
    int best_d = 1 << 30;
    for (size_t i = 0; i < N_FONTS; i++) {
        int d = abs(FONTS[i].size - size);
        if (d < best_d) {
            best_d = d;
            best = FONTS[i].font;
        }
    }
    return best;
}

cJSON *ue_font_sizes(void)
{
    cJSON *a = cJSON_CreateArray();
    for (size_t i = 0; i < N_FONTS; i++) {
        cJSON_AddItemToArray(a, cJSON_CreateNumber(FONTS[i].size));
    }
    return a;
}

/* ---- Apply -------------------------------------------------------------- */

static bool parse_value(const style_def_t *d, const cJSON *v, lv_style_value_t *out,
                        ue_ctx_t *ctx)
{
    int e;
    switch (d->type) {
    case T_INT:
        if (!cJSON_IsNumber(v)) {
            ue_warn(ctx, "style '%s' must be a number", d->name);
            return false;
        }
        out->num = (int32_t)v->valuedouble;
        return true;
    case T_SIZE:
        if (!ue_parse_size(v, &out->num)) {
            ue_warn(ctx, "style '%s': use pixels, \"N%%\" or \"content\"", d->name);
            return false;
        }
        return true;
    case T_RADIUS: {
        const char *s = cJSON_GetStringValue(v);
        if (s && strcmp(s, "circle") == 0) {
            out->num = LV_RADIUS_CIRCLE;
            return true;
        }
        if (!cJSON_IsNumber(v)) {
            ue_warn(ctx, "style 'radius' must be a number or \"circle\"");
            return false;
        }
        out->num = (int32_t)v->valuedouble;
        return true;
    }
    case T_COLOR:
        if (!ue_parse_color(v, &out->color)) {
            ue_warn(ctx, "style '%s': use \"#RRGGBB\", \"#RGB\" or a basic color name", d->name);
            return false;
        }
        return true;
    case T_OPA: {
        lv_opa_t o;
        if (!ue_parse_opa(v, &o)) {
            ue_warn(ctx, "style '%s': use 0-255, \"N%%\", \"cover\" or \"transp\"", d->name);
            return false;
        }
        out->num = o;
        return true;
    }
    case T_FONT:
        if (!cJSON_IsNumber(v)) {
            ue_warn(ctx, "style '%s' must be a pixel size, e.g. 24", d->name);
            return false;
        }
        out->ptr = ue_font_nearest((int)v->valuedouble);
        return true;
    case T_BOOL:
        if (!cJSON_IsBool(v)) {
            ue_warn(ctx, "style '%s' must be true or false", d->name);
            return false;
        }
        out->num = cJSON_IsTrue(v);
        return true;
    case T_TEXT_ALIGN:
        if (!ue_enum(v, TEXT_ALIGNS, &e, ctx, d->name)) {
            return false;
        }
        out->num = e;
        return true;
    case T_GRAD_DIR:
        if (!ue_enum(v, GRAD_DIRS, &e, ctx, d->name)) {
            return false;
        }
        out->num = e;
        return true;
    case T_TEXT_DECOR:
        if (!ue_enum(v, TEXT_DECORS, &e, ctx, d->name)) {
            return false;
        }
        out->num = e;
        return true;
    case T_BORDER_SIDE:
        if (cJSON_IsArray(v)) {
            int acc = 0;
            const cJSON *s;
            cJSON_ArrayForEach(s, v) {
                if (ue_enum(s, BORDER_SIDES, &e, ctx, d->name)) {
                    acc |= e;
                }
            }
            out->num = acc;
            return true;
        }
        if (!ue_enum(v, BORDER_SIDES, &e, ctx, d->name)) {
            return false;
        }
        out->num = e;
        return true;
    }
    return false;
}

void ue_apply_style_obj(lv_obj_t *obj, const cJSON *style, lv_style_selector_t sel,
                        ue_ctx_t *ctx)
{
    const cJSON *item;
    cJSON_ArrayForEach(item, style) {
        const char *k = item->string;
        bool done = false;
        for (size_t i = 0; i < sizeof(MULTI) / sizeof(MULTI[0]) && !done; i++) {
            if (strcmp(MULTI[i].name, k) == 0) {
                done = true;
                if (!cJSON_IsNumber(item)) {
                    ue_warn(ctx, "style '%s' must be a number", k);
                    break;
                }
                lv_style_value_t v = {.num = (int32_t)item->valuedouble};
                for (int p = 0; p < MULTI[i].n; p++) {
                    lv_obj_set_local_style_prop(obj, MULTI[i].props[p], v, sel);
                }
            }
        }
        for (size_t i = 0; i < N_STYLES && !done; i++) {
            if (strcmp(STYLES[i].name, k) == 0) {
                done = true;
                lv_style_value_t v;
                if (parse_value(&STYLES[i], item, &v, ctx)) {
                    lv_obj_set_local_style_prop(obj, STYLES[i].prop, v, sel);
                }
            }
        }
        if (!done) {
            ue_warn(ctx, "unknown style '%s' (see ui_list_widgets style_props)", k);
        }
    }
}

/** Parses "part" or "part:state" (state alone means main part). */
static bool parse_selector(const char *s, lv_style_selector_t *out, ue_ctx_t *ctx)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%s", s);
    char *colon = strchr(buf, ':');
    const char *part = buf, *state = NULL;
    if (colon) {
        *colon = '\0';
        state = colon + 1;
    }
    int p = LV_PART_MAIN, st = LV_STATE_DEFAULT;
    cJSON tmp = {0};
    tmp.type = cJSON_String;
    if (part[0]) {
        tmp.valuestring = (char *)part;
        bool is_part = false;
        for (const ue_enum_t *e = PARTS; e->name; e++) {
            if (strcmp(e->name, part) == 0) {
                p = e->value;
                is_part = true;
            }
        }
        if (!is_part && !state) {
            /* Allow a bare state, e.g. "pressed". */
            if (!ue_enum(&tmp, STATES, &st, ctx, "styles selector")) {
                return false;
            }
            *out = (lv_style_selector_t)(LV_PART_MAIN | st);
            return true;
        }
        if (!is_part) {
            ue_enum(&tmp, PARTS, &p, ctx, "styles part");
            return false;
        }
    }
    if (state && state[0]) {
        tmp.valuestring = (char *)state;
        if (!ue_enum(&tmp, STATES, &st, ctx, "styles state")) {
            return false;
        }
    }
    *out = (lv_style_selector_t)(p | st);
    return true;
}

void ue_apply_styles(lv_obj_t *obj, const cJSON *styles, ue_ctx_t *ctx)
{
    if (!cJSON_IsObject(styles)) {
        ue_warn(ctx, "'styles' must be {\"indicator\": {...}, \"main:pressed\": {...}}");
        return;
    }
    const cJSON *item;
    cJSON_ArrayForEach(item, styles) {
        lv_style_selector_t sel;
        if (!cJSON_IsObject(item)) {
            ue_warn(ctx, "styles.%s must be an object", item->string);
            continue;
        }
        if (parse_selector(item->string, &sel, ctx)) {
            ue_apply_style_obj(obj, item, sel, ctx);
        }
    }
}

static bool visit_style(const cJSON *style, lv_style_selector_t selector,
                         ue_style_visit_fn visit, void *user, ue_ctx_t *ctx)
{
    if (!cJSON_IsObject(style)) {
        ue_fail(ctx, "orientation styles must be objects");
        return false;
    }
    const cJSON *item;
    cJSON_ArrayForEach(item, style) {
        bool found = false;
        for (size_t i = 0; i < sizeof(MULTI) / sizeof(MULTI[0]); i++) {
            if (!strcmp(item->string, MULTI[i].name)) {
                for (int j = 0; j < MULTI[i].n; j++) {
                    visit(user, MULTI[i].props[j], selector);
                }
                found = true;
            }
        }
        for (size_t i = 0; i < N_STYLES; i++) {
            if (!strcmp(item->string, STYLES[i].name)) {
                visit(user, STYLES[i].prop, selector);
                found = true;
            }
        }
        if (!found) {
            ue_fail(ctx, "unknown orientation style '%s'", item->string);
            return false;
        }
    }
    return !ctx->failed;
}

bool ue_style_visit(const cJSON *node, ue_style_visit_fn visit, void *user, ue_ctx_t *ctx)
{
    const cJSON *style = ue_get(node, "style"), *styles = ue_get(node, "styles");
    if (style && !visit_style(style, 0, visit, user, ctx)) {
        return false;
    }
    if (styles && !cJSON_IsObject(styles)) {
        ue_fail(ctx, "orientation 'styles' must be a selector map");
        return false;
    }
    const cJSON *item;
    cJSON_ArrayForEach(item, styles) {
        lv_style_selector_t selector;
        if (!parse_selector(item->string, &selector, ctx)) {
            ue_fail(ctx, "invalid orientation style selector '%s'", item->string);
            return false;
        }
        if (!visit_style(item, selector, visit, user, ctx)) {
            return false;
        }
    }
    return !ctx->failed;
}

cJSON *ue_style_names(void)
{
    cJSON *a = cJSON_CreateArray();
    for (size_t i = 0; i < sizeof(MULTI) / sizeof(MULTI[0]); i++) {
        cJSON_AddItemToArray(a, cJSON_CreateString(MULTI[i].name));
    }
    for (size_t i = 0; i < N_STYLES; i++) {
        cJSON_AddItemToArray(a, cJSON_CreateString(STYLES[i].name));
    }
    return a;
}

/* ---- Symbols ------------------------------------------------------------ */

static const struct {
    const char *name;
    const char *sym;
} SYMBOLS[] = {
    {"audio", LV_SYMBOL_AUDIO}, {"video", LV_SYMBOL_VIDEO}, {"list", LV_SYMBOL_LIST},
    {"ok", LV_SYMBOL_OK}, {"close", LV_SYMBOL_CLOSE}, {"power", LV_SYMBOL_POWER},
    {"settings", LV_SYMBOL_SETTINGS}, {"home", LV_SYMBOL_HOME}, {"download", LV_SYMBOL_DOWNLOAD},
    {"drive", LV_SYMBOL_DRIVE}, {"refresh", LV_SYMBOL_REFRESH}, {"mute", LV_SYMBOL_MUTE},
    {"volume_mid", LV_SYMBOL_VOLUME_MID}, {"volume_max", LV_SYMBOL_VOLUME_MAX},
    {"image", LV_SYMBOL_IMAGE}, {"tint", LV_SYMBOL_TINT}, {"prev", LV_SYMBOL_PREV},
    {"play", LV_SYMBOL_PLAY}, {"pause", LV_SYMBOL_PAUSE}, {"stop", LV_SYMBOL_STOP},
    {"next", LV_SYMBOL_NEXT}, {"eject", LV_SYMBOL_EJECT}, {"left", LV_SYMBOL_LEFT},
    {"right", LV_SYMBOL_RIGHT}, {"plus", LV_SYMBOL_PLUS}, {"minus", LV_SYMBOL_MINUS},
    {"eye_open", LV_SYMBOL_EYE_OPEN}, {"eye_close", LV_SYMBOL_EYE_CLOSE},
    {"warning", LV_SYMBOL_WARNING}, {"shuffle", LV_SYMBOL_SHUFFLE}, {"up", LV_SYMBOL_UP},
    {"down", LV_SYMBOL_DOWN}, {"loop", LV_SYMBOL_LOOP}, {"directory", LV_SYMBOL_DIRECTORY},
    {"upload", LV_SYMBOL_UPLOAD}, {"call", LV_SYMBOL_CALL}, {"cut", LV_SYMBOL_CUT},
    {"copy", LV_SYMBOL_COPY}, {"save", LV_SYMBOL_SAVE}, {"bars", LV_SYMBOL_BARS},
    {"envelope", LV_SYMBOL_ENVELOPE}, {"charge", LV_SYMBOL_CHARGE}, {"paste", LV_SYMBOL_PASTE},
    {"bell", LV_SYMBOL_BELL}, {"keyboard", LV_SYMBOL_KEYBOARD}, {"gps", LV_SYMBOL_GPS},
    {"file", LV_SYMBOL_FILE}, {"wifi", LV_SYMBOL_WIFI}, {"battery_full", LV_SYMBOL_BATTERY_FULL},
    {"battery_3", LV_SYMBOL_BATTERY_3}, {"battery_2", LV_SYMBOL_BATTERY_2},
    {"battery_1", LV_SYMBOL_BATTERY_1}, {"battery_empty", LV_SYMBOL_BATTERY_EMPTY},
    {"usb", LV_SYMBOL_USB}, {"bluetooth", LV_SYMBOL_BLUETOOTH}, {"trash", LV_SYMBOL_TRASH},
    {"edit", LV_SYMBOL_EDIT}, {"backspace", LV_SYMBOL_BACKSPACE}, {"sd_card", LV_SYMBOL_SD_CARD},
    {"new_line", LV_SYMBOL_NEW_LINE}, {"bullet", LV_SYMBOL_BULLET},
};
#define N_SYMBOLS (sizeof(SYMBOLS) / sizeof(SYMBOLS[0]))

cJSON *ue_symbol_names(void)
{
    cJSON *a = cJSON_CreateArray();
    for (size_t i = 0; i < N_SYMBOLS; i++) {
        cJSON_AddItemToArray(a, cJSON_CreateString(SYMBOLS[i].name));
    }
    return a;
}

/* Every symbol is at most 3 UTF-8 bytes and every "{name}" at least 4, so the output is
 * never longer than the input. */
char *ue_text_expand(const char *s)
{
    if (!s || !strchr(s, '{')) {
        return NULL;
    }
    size_t n = strlen(s);
    char *out = lv_malloc(n + 1);
    if (!out) {
        return NULL;
    }
    size_t o = 0;
    for (size_t i = 0; i < n;) {
        if (s[i] == '{') {
            const char *close = strchr(s + i + 1, '}');
            size_t len = close ? (size_t)(close - (s + i + 1)) : 0;
            bool hit = false;
            for (size_t k = 0; close && k < N_SYMBOLS; k++) {
                if (strlen(SYMBOLS[k].name) == len &&
                    strncmp(SYMBOLS[k].name, s + i + 1, len) == 0) {
                    size_t sl = strlen(SYMBOLS[k].sym);
                    memcpy(out + o, SYMBOLS[k].sym, sl);
                    o += sl;
                    i += len + 2;
                    hit = true;
                    break;
                }
            }
            if (hit) {
                continue;
            }
        }
        out[o++] = s[i++];
    }
    out[o] = '\0';
    return out;
}

void ue_set_text(lv_obj_t *obj, const char *s, void (*setter)(lv_obj_t *, const char *))
{
    char *x = ue_text_expand(s);
    setter(obj, x ? x : s);
    lv_free(x);
}
