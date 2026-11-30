#include "tools_internal.h"
#include "ui_engine.h"

static esp_err_t get_events(const cJSON *args, mcp_result_t *res)
{
    ui_engine_report_t rep = {0};
    cJSON *out = ui_engine_get_events(args, &rep);
    if (!out) {
        return mcp_result_error(res, "%s", *rep.error ? rep.error : "out of memory");
    }
    mcp_result_json(res, out);
    return ESP_OK;
}

static const mcp_tool_t TOOLS[] = {
    {.name = "ui_get_events", .fn = get_events,
     .description = "Read events after exclusive since cursor (default 0); use returned next on "
      "the next poll. Non-consuming 64-entry ring supports multiple clients. dropped counts lost "
      "events since that cursor. Cursors reset at reboot. wait_ms (0..10000) waits for physical "
      "input without holding the display lock, but blocks other serialized MCP commands. "
      "Widgets with IDs default to clicked/value_changed/long_pressed; events:[names] replaces "
      "subscriptions, [] disables them. Other names: focused, defocused, ready, cancel, touch. "
      "Canvases also default to touch (press coordinates relative to the canvas). Blank app-screen "
      "presses emit root touch. Numeric controls include value; text is never queued. Programmatic "
      "updates do not emit input events. Display changes emit display_rotated.",
     .input_schema = "{\"type\":\"object\",\"properties\":{"
      "\"since\":{\"type\":\"integer\",\"minimum\":0},"
      "\"wait_ms\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":10000,\"default\":0}}}"},
};

esp_err_t tools_events_register(void)
{
    return tools_register_array(TOOLS, sizeof(TOOLS) / sizeof(TOOLS[0]));
}
