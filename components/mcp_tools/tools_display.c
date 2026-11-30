#include "tools_internal.h"
#include "ui_engine.h"

static esp_err_t finish(mcp_result_t *res, cJSON *out, ui_engine_report_t *rep)
{
    if (!out) {
        cJSON_Delete(rep->warnings);
        return mcp_result_error(res, "%s", *rep->error ? rep->error : "out of memory");
    }
    if (cJSON_GetArraySize(rep->warnings)) {
        cJSON_AddItemToObject(out, "warnings", rep->warnings);
    } else {
        cJSON_Delete(rep->warnings);
    }
    mcp_result_json(res, out);
    return ESP_OK;
}

static esp_err_t display_get(const cJSON *args, mcp_result_t *res)
{
    (void)args;
    cJSON *out = ui_engine_display_info();
    if (!out) {
        return mcp_result_error(res, "out of memory");
    }
    mcp_result_json(res, out);
    return ESP_OK;
}

static esp_err_t display_set(const cJSON *args, mcp_result_t *res)
{
    ui_engine_report_t rep = {.warnings = cJSON_CreateArray()};
    cJSON *out = ui_engine_display_set(args, &rep);
    return finish(res, out, &rep);
}

static esp_err_t layout_report(const cJSON *args, mcp_result_t *res)
{
    (void)args;
    ui_engine_report_t rep = {.warnings = cJSON_CreateArray()};
    cJSON *out = ui_engine_layout_report(&rep);
    return finish(res, out, &rep);
}

static const mcp_tool_t TOOLS[] = {
    {.name = "display_get", .fn = display_get,
     .description = "Read current width, height, rotation, orientation, brightness and content "
      "area below the toolbar. Call before designing a layout; prefer percent sizes and flow:auto.",
     .input_schema = "{\"type\":\"object\",\"properties\":{}}"},
    {.name = "display_set", .fn = display_set,
     .description = "Set clockwise rotation (0/90/180/270) OR orientation (portrait/landscape), "
      "and/or brightness (0..100). Settings persist across power cycles by default; persist:false "
      "is temporary. Auto layouts adapt. Canvas on_rotate defaults to aspect-fit scale, preserving "
      "pixels; keep centers the original buffer, clear resizes and clears. Emits display_rotated "
      "for ui_get_events. Returns new display geometry and persisted status.",
     .input_schema = "{\"type\":\"object\",\"properties\":{"
      "\"rotation\":{\"type\":\"integer\",\"enum\":[0,90,180,270]},"
      "\"orientation\":{\"enum\":[\"portrait\",\"landscape\"]},"
      "\"brightness\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":100},"
      "\"persist\":{\"type\":\"boolean\",\"default\":true}}}"},
    {.name = "ui_layout_report", .fn = layout_report,
     .description = "Heuristically report parent overflow, sibling overlap and clipped label text "
      "on the app screen. Hidden subtrees are ignored. Up to 64 issues; intentional overlays and "
      "scrolling content may also be reported. Does not switch screens.",
     .input_schema = "{\"type\":\"object\",\"properties\":{}}"},
};

esp_err_t tools_display_register(void)
{
    return tools_register_array(TOOLS, sizeof(TOOLS) / sizeof(TOOLS[0]));
}
