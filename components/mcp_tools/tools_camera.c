#include <stdio.h>
#include "board_api.h"
#include "tools_internal.h"
#include "ui_engine.h"

static esp_err_t tool_camera_capture(const cJSON *args, mcp_result_t *res)
{
    ui_engine_report_t rep = {.warnings = cJSON_CreateArray()};
    ui_engine_image_t image;
    cJSON *info = NULL;
    esp_err_t err = ui_engine_camera_capture(args, &image, &info, &rep);
    if (err == ESP_OK) {
        err = mcp_result_image(res, "image/jpeg", image.data, image.len);
        ui_engine_image_free(&image);
        if (err != ESP_OK) {
            cJSON_Delete(info);
            cJSON_Delete(rep.warnings);
            return mcp_result_error(res, "image result failed: %s", esp_err_to_name(err));
        }
        cJSON_AddTrueToObject(info, "ok");
        if (cJSON_GetArraySize(rep.warnings)) {
            cJSON_AddItemToObject(info, "warnings", rep.warnings);
        } else {
            cJSON_Delete(rep.warnings);
        }
        mcp_result_json(res, info);
        return ESP_OK;
    }
    cJSON_Delete(rep.warnings);
    return mcp_result_error(res, "%s", rep.error[0] ? rep.error : esp_err_to_name(err));
}

static esp_err_t tool_camera_status(const cJSON *args, mcp_result_t *res)
{
    board_camera_status_t st;
    board_camera_status(&st, true);
    cJSON *out = cJSON_CreateObject();
    cJSON_AddBoolToObject(out, "ready", st.ready);
    cJSON_AddBoolToObject(out, "streaming", st.streaming);
    if (st.sensor) {
        cJSON_AddStringToObject(out, "sensor", st.sensor);
        cJSON_AddNumberToObject(out, "width", st.width);
        cJSON_AddNumberToObject(out, "height", st.height);
        cJSON_AddStringToObject(out, "format", st.format);
    }
    if (st.error) {
        cJSON_AddStringToObject(out, "error", st.error);
    }
    mcp_result_json(res, out);
    return ESP_OK;
}

static const mcp_tool_t TOOLS[] = {
    {.name = "camera_capture", .fn = tool_camera_capture,
     .description = "Take a photo with the device camera and return it as MCP JPEG image content "
      "plus {width,height,bytes,sensor_width,sensor_height}. width=160..1280 (default 640, aspect "
      "preserved), quality=10..95 (default 70), hflip/vflip mirror the image. show_on_screen=true "
      "also displays it in image widget id (default 'camera', created full-size in parent if "
      "missing). The first capture after ~10 s idle takes longer (sensor warm-up).",
     .input_schema = "{\"type\":\"object\",\"properties\":{"
      "\"width\":{\"type\":\"integer\",\"minimum\":160,\"maximum\":1280,\"default\":640},"
      "\"quality\":{\"type\":\"integer\",\"minimum\":10,\"maximum\":95,\"default\":70},"
      "\"hflip\":{\"type\":\"boolean\"},\"vflip\":{\"type\":\"boolean\"},"
      "\"show_on_screen\":{\"type\":\"boolean\"},\"id\":{\"type\":\"string\"},"
      "\"parent\":{\"type\":\"string\"}}}"},
    {.name = "camera_status", .fn = tool_camera_status,
     .description = "Report whether the camera sensor is detected, its native resolution and "
      "format, whether it is streaming, and the last error.",
     .input_schema = "{\"type\":\"object\",\"properties\":{}}"},
};

esp_err_t tools_camera_register(void)
{
    if (!board_get_caps()->has_camera) {
        return ESP_OK;
    }
    return tools_register_array(TOOLS, sizeof(TOOLS) / sizeof(TOOLS[0]));
}
