/**
 * @file tools_ui.c
 * @brief UI tools: render/update/delete/clear widgets on the LLM screen, inspect the tree.
 */
#include <string.h>
#include "cJSON.h"
#include "esp_log.h"
#include "tools_internal.h"
#include "ui_engine.h"

static const char *TAG = "tools_ui";

static void rep_init(ui_engine_report_t *rep)
{
    memset(rep, 0, sizeof(*rep));
    rep->warnings = cJSON_CreateArray();
}

/** Success: {ok, <count_key>: n, warnings?}; failure: error text plus the warnings. */
static esp_err_t finish(mcp_result_t *res, esp_err_t err, ui_engine_report_t *rep,
                        const char *count_key)
{
    int nw = rep->warnings ? cJSON_GetArraySize(rep->warnings) : 0;
    if (err != ESP_OK) {
        char *w = nw ? cJSON_PrintUnformatted(rep->warnings) : NULL;
        ESP_LOGW(TAG, "failed: %s", rep->error);
        err = mcp_result_error(res, "%s%s%s", rep->error[0] ? rep->error : esp_err_to_name(err),
                               w ? " | warnings: " : "", w ? w : "");
        cJSON_free(w);
        cJSON_Delete(rep->warnings);
        return err;
    }
    cJSON *o = cJSON_CreateObject();
    cJSON_AddTrueToObject(o, "ok");
    if (count_key) {
        cJSON_AddNumberToObject(o, count_key, rep->created);
    }
    if (nw) {
        cJSON_AddItemToObject(o, "warnings", rep->warnings);
    } else {
        cJSON_Delete(rep->warnings);
    }
    mcp_result_json(res, o);
    return ESP_OK;
}

static esp_err_t tool_ui_render(const cJSON *args, mcp_result_t *res)
{
    const cJSON *widgets = cJSON_GetObjectItemCaseSensitive(args, "widgets");
    if (!cJSON_IsArray(widgets) && !cJSON_IsObject(widgets)) {
        return mcp_result_error(res, "'widgets' must be a node object or an array of nodes");
    }
    const char *mode = mcp_arg_str(args, "mode", "replace");
    bool append;
    if (strcmp(mode, "replace") == 0) {
        append = false;
    } else if (strcmp(mode, "append") == 0) {
        append = true;
    } else {
        return mcp_result_error(res, "'mode' must be \"replace\" or \"append\"");
    }
    ui_engine_report_t rep;
    rep_init(&rep);
    esp_err_t err = ui_engine_render(widgets, mcp_arg_str(args, "parent", NULL), append, &rep);
    return finish(res, err, &rep, "created");
}

static esp_err_t tool_ui_update(const cJSON *args, mcp_result_t *res)
{
    const cJSON *updates = cJSON_GetObjectItemCaseSensitive(args, "updates");
    const char *id = mcp_arg_str(args, "id", NULL);
    ui_engine_report_t rep;
    rep_init(&rep);
    esp_err_t err = ESP_OK;
    if (cJSON_IsArray(updates)) {
        const cJSON *u;
        int done = 0;
        cJSON_ArrayForEach(u, updates) {
            const char *uid = mcp_arg_str(u, "id", NULL);
            const cJSON *props = cJSON_GetObjectItemCaseSensitive(u, "props");
            if (!uid || !cJSON_IsObject(props)) {
                snprintf(rep.error, sizeof(rep.error),
                         "updates[%d] needs 'id' and a 'props' object (%d applied before)",
                         done, done);
                err = ESP_ERR_INVALID_ARG;
                break;
            }
            err = ui_engine_update(uid, props, &rep);
            if (err != ESP_OK) {
                size_t l = strlen(rep.error);
                snprintf(rep.error + l, sizeof(rep.error) - l, " (updates[%d]; %d applied before)",
                         done, done);
                break;
            }
            done++;
        }
        rep.created = done;
    } else if (id) {
        const cJSON *props = cJSON_GetObjectItemCaseSensitive(args, "props");
        if (!cJSON_IsObject(props)) {
            cJSON_Delete(rep.warnings);
            return mcp_result_error(res, "'props' must be an object");
        }
        err = ui_engine_update(id, props, &rep);
    } else {
        cJSON_Delete(rep.warnings);
        return mcp_result_error(res, "give 'id' + 'props', or 'updates': [{id, props}, ...]");
    }
    return finish(res, err, &rep, "updated");
}

static esp_err_t tool_ui_delete(const cJSON *args, mcp_result_t *res)
{
    const cJSON *ids = cJSON_GetObjectItemCaseSensitive(args, "ids");
    const char *id = mcp_arg_str(args, "id", NULL);
    ui_engine_report_t rep;
    rep_init(&rep);
    esp_err_t err = ESP_OK;
    int deleted = 0;
    if (cJSON_IsArray(ids)) {
        const cJSON *it;
        cJSON_ArrayForEach(it, ids) {
            const char *s = cJSON_GetStringValue(it);
            if (!s) {
                snprintf(rep.error, sizeof(rep.error), "'ids' must contain strings");
                err = ESP_ERR_INVALID_ARG;
                break;
            }
            if ((err = ui_engine_delete(s, &rep)) != ESP_OK) {
                size_t l = strlen(rep.error);
                snprintf(rep.error + l, sizeof(rep.error) - l, " (%d deleted before)", deleted);
                break;
            }
            deleted++;
        }
        rep.created = deleted;
    } else if (id) {
        if ((err = ui_engine_delete(id, &rep)) == ESP_OK) {
            rep.created = 1;
        }
    } else {
        cJSON_Delete(rep.warnings);
        return mcp_result_error(res, "give 'id' or 'ids'");
    }
    return finish(res, err, &rep, "deleted");
}

static esp_err_t tool_ui_clear(const cJSON *args, mcp_result_t *res)
{
    ui_engine_report_t rep;
    rep_init(&rep);
    esp_err_t err = ui_engine_clear(mcp_arg_str(args, "bg_color", NULL), &rep);
    return finish(res, err, &rep, NULL);
}

static esp_err_t tool_ui_get_tree(const cJSON *args, mcp_result_t *res)
{
    ui_engine_report_t rep;
    memset(&rep, 0, sizeof(rep));
    cJSON *tree = ui_engine_get_tree(mcp_arg_str(args, "id", NULL), &rep);
    if (!tree) {
        return mcp_result_error(res, "%s", rep.error[0] ? rep.error : "failed");
    }
    mcp_result_json(res, tree);
    return ESP_OK;
}

static esp_err_t tool_ui_list_widgets(const cJSON *args, mcp_result_t *res)
{
    (void)args;
    cJSON *o = ui_engine_list_widgets();
    if (!o) {
        return mcp_result_error(res, "out of memory");
    }
    cJSON_AddItemToObject(o, "display", ui_engine_display_info());
    mcp_result_json(res, o);
    return ESP_OK;
}

/** Wraps an engine result object: {ok, ...result, warnings?}. */
static esp_err_t finish_obj(mcp_result_t *res, cJSON *out, ui_engine_report_t *rep)
{
    if (!out) {
        esp_err_t err = finish(res, ESP_FAIL, rep, NULL);
        return err;
    }
    cJSON *o = cJSON_CreateObject();
    cJSON_AddTrueToObject(o, "ok");
    cJSON *it = out->child;
    while (it) {
        cJSON *next = it->next;
        cJSON_AddItemToObject(o, it->string, cJSON_DetachItemViaPointer(out, it));
        it = next;
    }
    cJSON_Delete(out);
    if (rep->warnings && cJSON_GetArraySize(rep->warnings)) {
        cJSON_AddItemToObject(o, "warnings", rep->warnings);
    } else {
        cJSON_Delete(rep->warnings);
    }
    mcp_result_json(res, o);
    return ESP_OK;
}

static esp_err_t tool_ui_widget_call(const cJSON *args, mcp_result_t *res)
{
    const char *id = mcp_arg_str(args, "id", NULL);
    const char *method = mcp_arg_str(args, "method", NULL);
    if (!method) {
        return mcp_result_error(res, "'method' is required");
    }
    ui_engine_report_t rep;
    rep_init(&rep);
    cJSON *out = ui_engine_call(id, method, cJSON_GetObjectItemCaseSensitive(args, "args"), &rep);
    return finish_obj(res, out, &rep);
}

static esp_err_t tool_ui_animate(const cJSON *args, mcp_result_t *res)
{
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(args, "animations");
    ui_engine_report_t rep;
    rep_init(&rep);
    if (!cJSON_IsArray(list)) {
        return finish_obj(res, ui_engine_animate(args, &rep), &rep);
    }
    cJSON *started = cJSON_CreateArray();
    const cJSON *spec;
    int i = 0;
    cJSON_ArrayForEach(spec, list) {
        cJSON *r = ui_engine_animate(spec, &rep);
        if (!r) {
            size_t l = strlen(rep.error);
            snprintf(rep.error + l, sizeof(rep.error) - l, " (animations[%d]; %d started before)",
                     i, i);
            cJSON_Delete(started);
            return finish(res, ESP_FAIL, &rep, NULL);
        }
        cJSON_AddItemToArray(started, r);
        i++;
    }
    cJSON *out = cJSON_CreateObject();
    cJSON_AddItemToObject(out, "animations", started);
    return finish_obj(res, out, &rep);
}

#define NODE_DESC                                                                            \
    "Node: {\"type\": <widget>, \"id\": \"unique_name\", <props>, \"children\": [nodes]}. "  \
    "Sizes (w/h/x/y): pixels, \"N%\" of parent, \"content\" or \"fill\". Layout: "         \
    "\"flow\": row|column|row_wrap|column_wrap|auto (row in landscape, column in "          \
    "portrait), \"gap\", \"flex_align\", \"cross_align\", \"flex_grow\"; or \"grid\": "     \
    "{cols:[..], rows:[..]} with \"cell\" on children. \"style\": {bg_color:\"#RRGGBB\", " \
    "text_color, font_size, radius, pad_all, border_width, ...}; \"styles\": "             \
    "{\"indicator\": {...}, \"main:pressed\": {...}}. Text may contain {symbol} names "     \
    "like {wifi} {ok} {home}. Optional \"portrait\"/\"landscape\" property objects override " \
    "the base for that orientation and are re-applied on rotation; ui_update replaces a supplied " \
    "override object ({} removes it). No structural/source/link overrides; resize canvases via " \
    "on_rotate or their parent. Call ui_list_widgets for every type, prop and style key."

static const mcp_tool_t TOOLS[] = {
    {
        .name = "ui_render",
        .description =
            "Draws widgets on the device screen (switches to the app screen automatically). "
            "mode \"replace\" (default) removes the parent's previous children first; "
            "\"append\" adds to them. Check device_info display.content for the usable area "
            "and prefer flex layouts with percent sizes so it fits any resolution. " NODE_DESC
            " Unknown props/bad values only produce warnings; unknown types or duplicate ids "
            "fail the whole call with nothing changed.",
        .input_schema =
            "{\"type\":\"object\",\"properties\":{"
            "\"widgets\":{\"description\":\"A node object or an array of nodes\","
            "\"type\":[\"array\",\"object\"]},"
            "\"parent\":{\"type\":\"string\",\"description\":\"Parent id; default is the "
            "screen\"},"
            "\"mode\":{\"type\":\"string\",\"enum\":[\"replace\",\"append\"],"
            "\"default\":\"replace\"}"
            "},\"required\":[\"widgets\"]}",
        .fn = tool_ui_render,
    },
    {
        .name = "ui_update",
        .description =
            "Changes properties of existing widgets by id (text, value, style, hidden, ...). "
            "Same keys as ui_render except type/id/children. Use 'updates' to change many "
            "widgets in one call (applied in order, stops at the first error).",
        .input_schema =
            "{\"type\":\"object\",\"properties\":{"
            "\"id\":{\"type\":\"string\"},"
            "\"props\":{\"type\":\"object\"},"
            "\"updates\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"properties\":{"
            "\"id\":{\"type\":\"string\"},\"props\":{\"type\":\"object\"}},"
            "\"required\":[\"id\",\"props\"]}}"
            "}}",
        .fn = tool_ui_update,
    },
    {
        .name = "ui_delete",
        .description = "Deletes widgets (and their children) by id.",
        .input_schema = "{\"type\":\"object\",\"properties\":{"
                        "\"id\":{\"type\":\"string\"},"
                        "\"ids\":{\"type\":\"array\",\"items\":{\"type\":\"string\"}}}}",
        .fn = tool_ui_delete,
    },
    {
        .name = "ui_clear",
        .description = "Removes all widgets from the app screen; optionally sets its background.",
        .input_schema = "{\"type\":\"object\",\"properties\":{"
                        "\"bg_color\":{\"type\":\"string\",\"description\":\"#RRGGBB\"}}}",
        .fn = tool_ui_clear,
    },
    {
        .name = "ui_get_tree",
        .description = "Returns the widget tree: id, type, absolute x/y/w/h on screen, "
                       "state and current values (text, value, ...). Use it to verify a "
                       "layout fits or to read user changes.",
        .input_schema = "{\"type\":\"object\",\"properties\":{"
                        "\"id\":{\"type\":\"string\",\"description\":\"Subtree root; default "
                        "is the whole screen\"}}}",
        .fn = tool_ui_get_tree,
    },
    {
        .name = "ui_list_widgets",
        .description = "Lists widget types with their props, common props, style keys, "
                       "selectors, available font sizes, {symbol} names, limits and the "
                       "display geometry.",
        .input_schema = "{\"type\":\"object\",\"properties\":{}}",
        .fn = tool_ui_list_widgets,
    },
    {
        .name = "ui_widget_call",
        .description =
            "Runs a widget method, e.g. chart add_point {series, value}, tabview set_active "
            "{index}, textarea add_text {text}, msgbox close, dropdown open, menu set_page "
            "{page}, or the common scroll_to/scroll_by/scroll_to_view/get_scroll/"
            "move_foreground/move_background. ui_list_widgets lists each type's methods.",
        .input_schema = "{\"type\":\"object\",\"properties\":{"
                        "\"id\":{\"type\":\"string\",\"description\":\"Widget id (default: "
                        "root)\"},"
                        "\"method\":{\"type\":\"string\"},"
                        "\"args\":{\"type\":\"object\"}},\"required\":[\"method\"]}",
        .fn = tool_ui_widget_call,
    },
    {
        .name = "ui_animate",
        .description =
            "Animates a widget property from its current value (or 'from') to 'to'. prop: x, "
            "y, w, h, opa (0-255), angle (degrees), zoom (percent), translate_x, translate_y, "
            "value (bar/slider/arc/spinbox). In flex/grid layouts use translate_x/y rather "
            "than x/y. path: linear|ease_in|ease_out|ease_in_out (default)|overshoot|bounce|"
            "step. repeat: count or \"infinite\"; playback: true plays it back. {id, stop: "
            "true, prop?} stops animations. 'animations': [specs] starts several at once.",
        .input_schema =
            "{\"type\":\"object\",\"properties\":{"
            "\"id\":{\"type\":\"string\"},"
            "\"prop\":{\"type\":\"string\",\"enum\":[\"x\",\"y\",\"w\",\"h\",\"opa\","
            "\"angle\",\"zoom\",\"translate_x\",\"translate_y\",\"value\"]},"
            "\"from\":{\"type\":\"number\"},\"to\":{\"type\":\"number\"},"
            "\"duration\":{\"type\":\"integer\",\"default\":500},"
            "\"delay\":{\"type\":\"integer\",\"default\":0},"
            "\"path\":{\"type\":\"string\",\"enum\":[\"linear\",\"ease_in\",\"ease_out\","
            "\"ease_in_out\",\"overshoot\",\"bounce\",\"step\"]},"
            "\"repeat\":{\"type\":[\"integer\",\"string\"],\"description\":\"count or "
            "\\\"infinite\\\"\"},"
            "\"repeat_delay\":{\"type\":\"integer\"},"
            "\"playback\":{\"type\":\"boolean\"},"
            "\"stop\":{\"type\":\"boolean\"},"
            "\"animations\":{\"type\":\"array\",\"items\":{\"type\":\"object\"},"
            "\"description\":\"Several specs, each with the keys above\"}}}",
        .fn = tool_ui_animate,
    },
};

esp_err_t tools_ui_register(void)
{
    return tools_register_array(TOOLS, sizeof(TOOLS) / sizeof(TOOLS[0]));
}
