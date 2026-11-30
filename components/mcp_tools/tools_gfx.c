#include <string.h>
#include <stdio.h>
#include "tools_internal.h"
#include "ui_engine.h"

static ui_engine_report_t report(void)
{
    return (ui_engine_report_t){.warnings = cJSON_CreateArray()};
}

static esp_err_t finish(mcp_result_t *res, cJSON *out, ui_engine_report_t *rep)
{
    if (!out) {
        cJSON_Delete(rep->warnings);
        return mcp_result_error(res, "%s", rep->error[0] ? rep->error : "out of memory");
    }
    cJSON_AddTrueToObject(out, "ok");
    if (cJSON_GetArraySize(rep->warnings)) {
        cJSON_AddItemToObject(out, "warnings", rep->warnings);
    } else {
        cJSON_Delete(rep->warnings);
    }
    mcp_result_json(res, out);
    return ESP_OK;
}

static esp_err_t tool_canvas_create(const cJSON *args, mcp_result_t *res)
{
    ui_engine_report_t rep = report();
    cJSON *node = cJSON_Duplicate(args, true);
    if (!node) {
        return finish(res, NULL, &rep);
    }
    cJSON_DeleteItemFromObjectCaseSensitive(node, "parent");
    cJSON_AddStringToObject(node, "type", "canvas");
    if (!cJSON_GetObjectItemCaseSensitive(node, "id")) {
        cJSON_AddStringToObject(node, "id", "canvas");
    }
    esp_err_t err = ui_engine_render(node, mcp_arg_str(args, "parent", NULL), true, &rep);
    cJSON_Delete(node);
    cJSON *out = err == ESP_OK ? cJSON_CreateObject() : NULL;
    if (out) {
        cJSON_AddStringToObject(out, "id", mcp_arg_str(args, "id", "canvas"));
    }
    return finish(res, out, &rep);
}

static esp_err_t tool_canvas_draw(const cJSON *args, mcp_result_t *res)
{
    ui_engine_report_t rep = report();
    cJSON *out = ui_engine_canvas_draw(args, &rep);
    return finish(res, out, &rep);
}

static esp_err_t tool_canvas_set_pixels(const cJSON *args, mcp_result_t *res)
{
    ui_engine_report_t rep = report();
    cJSON *out = ui_engine_canvas_set_pixels(args, &rep);
    return finish(res, out, &rep);
}

static esp_err_t tool_canvas_load_image(const cJSON *args, mcp_result_t *res)
{
    ui_engine_report_t rep = report();
    cJSON *out = ui_engine_image_load(args, &rep);
    return finish(res, out, &rep);
}

static esp_err_t tool_canvas_unload_image(const cJSON *args, mcp_result_t *res)
{
    ui_engine_report_t rep = report();
    cJSON *out = ui_engine_image_unload(mcp_arg_str(args, "ref", NULL), &rep);
    return finish(res, out, &rep);
}

static esp_err_t capture(const cJSON *args, mcp_result_t *res, bool canvas_only)
{
    ui_engine_report_t rep = report();
    ui_engine_image_t image;
    if (ui_engine_screenshot(args, canvas_only, &image, &rep) != ESP_OK) {
        return finish(res, NULL, &rep);
    }
    esp_err_t err = mcp_result_image(res, "image/jpeg", image.data, image.len);
    cJSON *out = err == ESP_OK ? cJSON_CreateObject() : NULL;
    if (out) {
        cJSON_AddNumberToObject(out, "width", image.width);
        cJSON_AddNumberToObject(out, "height", image.height);
        cJSON_AddNumberToObject(out, "bytes", image.len);
        cJSON_AddStringToObject(out, "mimeType", "image/jpeg");
    } else {
        snprintf(rep.error, sizeof(rep.error), "image result failed: %s", esp_err_to_name(err));
    }
    ui_engine_image_free(&image);
    return finish(res, out, &rep);
}

static esp_err_t tool_canvas_get_image(const cJSON *args, mcp_result_t *res)
{
    return capture(args, res, true);
}

static esp_err_t tool_ui_screenshot(const cJSON *args, mcp_result_t *res)
{
    return capture(args, res, false);
}

#define OBJECT "{\"type\":\"object\",\"properties\":{"
#define ID "\"id\":{\"type\":\"string\"},"
#define GEOMETRY "\"x\":{\"type\":\"integer\"},\"y\":{\"type\":\"integer\"}," \
                 "\"w\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":2048}," \
                 "\"h\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":2048}"
#define CAPTURE_SCHEMA OBJECT ID GEOMETRY "," \
    "\"quality\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":100,\"default\":85}," \
    "\"max_width\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":2048}," \
    "\"max_height\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":2048}}}"

static const mcp_tool_t TOOLS[] = {
    {.name = "canvas_create", .fn = tool_canvas_create,
     .description = "Append a pixel canvas without replacing existing widgets. Default id 'canvas', "
      "size = parent content. Use ui_update for geometry/style, ui_delete to delete. "
      "Resizing/reformatting clears pixels. RGB565 is opaque (2 bytes/pixel); ARGB8888 supports alpha "
      "(4 bytes/pixel). Canvas/image pixels share a PSRAM budget (ui_list_widgets.graphics).",
     .input_schema = OBJECT ID "\"parent\":{\"type\":\"string\"}," GEOMETRY ","
      "\"format\":{\"enum\":[\"rgb565\",\"argb8888\"]},"
      "\"on_rotate\":{\"enum\":[\"scale\",\"keep\",\"clear\",\"redraw\"],\"default\":\"scale\"},"
      "\"bg\":{\"type\":\"string\",\"description\":\"Color or transparent\"},"
      "\"style\":{\"type\":\"object\"}}}"},
    {.name = "canvas_draw", .fn = tool_canvas_draw,
     .description = "Draw ops in order on a canvas (default id 'canvas'; auto-created if missing). "
      "Each op is {op,...}: fill/clear(color,opa); rect(x,y,w,h,radius,fill,border_width,border_color,gradient); "
      "circle(x,y,r,fill,border_width); line(x,y,x2,y2,width,rounded); "
      "polyline(points,width); polygon/triangle(points,fill,border_width,border_color); "
      "ellipse(x,y,rx,ry,fill,border_width); bezier(points=[4 control points],width); "
      "arc(x,y,r,start,end,width,rounded); text(x,y,text,font_size,w,h,align); "
      "image(x,y,src|ref,w,h,angle); pixel(x,y). Common color=#RRGGBB/name/integer, opa=0..255. "
      "Points are [x,y] or {x,y}. normalized=true scales coordinates to 0..1 (also per-op). "
      "Circle/ellipse/arc x,y are centers. Image angle is tenths of a degree; arc angles are degrees. "
      "Rect/circle gradient={type:horizontal|vertical|linear|radial|conical,"
      "stops:[color or {color,pos:0..255,opa}],x1,y1,x2,y2,cx,cy,r,start,end,extend:pad|repeat|reflect}; "
      "gradient coordinates are local pixels. Up to 1024 ops and 256 points per shape. "
      "Errors report how many preceding ops were applied. Clear with {op:'clear',color:'transparent'}. "
      "Successful ops are recorded (a fill/clear drops earlier ones; 256 KB/256 calls per canvas) so "
      "on_rotate='redraw' can resize to the parent and replay them; canvas_set_pixels disables replay "
      "until the next fill/clear.",
     .input_schema = OBJECT ID "\"ops\":{\"type\":\"array\",\"maxItems\":1024,"
      "\"items\":{\"type\":\"object\",\"required\":[\"op\"],"
      "\"properties\":{\"op\":{\"enum\":[\"fill\",\"clear\",\"rect\",\"circle\",\"line\",\"polyline\","
      "\"polygon\",\"triangle\",\"ellipse\",\"bezier\",\"arc\",\"text\",\"image\",\"pixel\"]}}}},"
      "\"normalized\":{\"type\":\"boolean\"}," GEOMETRY ","
      "\"format\":{\"enum\":[\"rgb565\",\"argb8888\"]},\"bg\":{\"type\":\"string\"},"
      "\"parent\":{\"type\":\"string\"}},\"required\":[\"ops\"]}"},
    {.name = "canvas_set_pixels", .fn = tool_canvas_set_pixels,
     .description = "Write pixels to an existing canvas (default id 'canvas'). Give exactly one form: "
      "pixels:[colors] + w,h; rows:[[colors]] (dimensions inferred); "
      "palette:[colors] + indices:[integers] + w,h; palette + indices_str + w,h "
      "(one character per pixel, alphabet 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz+/); "
      "points:[{x,y,color,opa?}]; or data:base64 + w,h + format:rgb565 (LE)|rgb888|rgba8888|l8. "
      "Optional x,y offset, scale=1..64 (pixel replication), opa=0..255. "
      "Colors are #RRGGBB/names/integers. Alpha blends over existing pixels; out-of-bounds pixels clip. "
      "On malformed data, valid preceding pixels may already be applied.",
     .input_schema = OBJECT ID GEOMETRY ","
      "\"pixels\":{\"type\":\"array\"},\"rows\":{\"type\":\"array\"},"
      "\"palette\":{\"type\":\"array\",\"maxItems\":256},\"indices\":{\"type\":\"array\"},"
      "\"indices_str\":{\"type\":\"string\"},\"points\":{\"type\":\"array\",\"maxItems\":65536},"
      "\"data\":{\"type\":\"string\"},\"format\":{\"enum\":[\"rgb565\",\"rgb888\",\"rgba8888\",\"l8\"]},"
      "\"scale\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":64},\"opa\":{\"type\":\"integer\"}}}"},
    {.name = "canvas_load_image", .fn = tool_canvas_load_image,
     .description = "Decode base64 PNG/JPEG/BMP (data URLs accepted) into a reusable named image ref. "
      "PNG alpha is preserved. Max 2048 pixels per side, 32 named images. Replacing a name does not "
      "change widgets already using the previous image. Use ref in canvas_draw image ops or ui_render "
      "type:image; unload when unused. No file/network URLs are fetched.",
     .input_schema = OBJECT "\"name\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":31},"
      "\"src\":{\"type\":\"string\"}},\"required\":[\"name\",\"src\"]}"},
    {.name = "canvas_unload_image", .fn = tool_canvas_unload_image,
     .description = "Remove a named image ref. Widgets already displaying it keep their pixels "
      "until they are deleted or their source changes. ui_clear does not unload named images.",
     .input_schema = OBJECT "\"ref\":{\"type\":\"string\"}},\"required\":[\"ref\"]}"},
    {.name = "canvas_get_image", .fn = tool_canvas_get_image,
     .description = "Return canvas pixels as MCP JPEG image content (default id 'canvas'). "
      "Optional x,y,w,h crop, quality=1..100, max_width/max_height for aspect-preserving box "
      "downscaling. Transparent pixels composite onto black. Ignores widget transforms/styles.",
     .input_schema = CAPTURE_SCHEMA},
    {.name = "ui_screenshot", .fn = tool_ui_screenshot,
     .description = "Return the active screen (including toolbar) as MCP JPEG image content, or "
      "capture one widget and its children with id. Does not switch screens. Optional x,y,w,h crop "
      "(relative to the captured image), quality=1..100, max_width/max_height for aspect-preserving "
      "box downscaling. Response also contains image dimensions, MIME type and byte count.",
     .input_schema = CAPTURE_SCHEMA},
};

esp_err_t tools_gfx_register(void)
{
    return tools_register_array(TOOLS, sizeof(TOOLS) / sizeof(TOOLS[0]));
}
