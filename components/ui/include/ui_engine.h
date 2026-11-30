/**
 * @file ui_engine.h
 * @brief JSON-driven LVGL UI for remote clients (the MCP ui_* tools).
 *
 * Widgets live on a dedicated "LLM screen" whose content area starts below
 * the toolbar. Rendering or updating switches to that screen automatically.
 * Every node is a JSON object `{"type": ..., "id": ..., <props>, "children": [...]}`;
 * ui_engine_list_widgets() describes the supported types and properties.
 *
 * All functions take the display lock themselves and may be called from any
 * task except the LVGL task. Unknown properties and bad values produce
 * warnings (the rest of the node is still applied); unknown widget types,
 * duplicate ids and limit violations are errors and leave the screen as it
 * was before the call.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "cJSON.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Outcome details of an engine call. */
typedef struct {
    cJSON *warnings;  /**< Array of strings; created by the caller (may be NULL to discard). */
    char error[256];  /**< Human-readable reason when the call fails. */
    int created;      /**< Widgets created (render) or updated (update). */
} ui_engine_report_t;

/**
 * @brief Creates widgets from JSON.
 *
 * @param widgets   A node object or an array of nodes.
 * @param parent_id Parent widget id; NULL/"" (or "root") = the screen content area.
 * @param append    false: delete the parent's existing children first.
 */
esp_err_t ui_engine_render(const cJSON *widgets, const char *parent_id, bool append,
                           ui_engine_report_t *rep);

/** @brief Applies properties (same keys as in render, no "type"/"children") to widget @p id. */
esp_err_t ui_engine_update(const char *id, const cJSON *props, ui_engine_report_t *rep);

/** @brief Deletes widget @p id and its children. */
esp_err_t ui_engine_delete(const char *id, ui_engine_report_t *rep);

/** @brief Deletes all widgets; optionally sets the screen background ("#RRGGBB"). */
esp_err_t ui_engine_clear(const char *bg_color, ui_engine_report_t *rep);

/**
 * @brief Describes the widget tree (ids, types, absolute x/y/w/h, key values).
 * @param id Subtree root; NULL/"" for the whole screen.
 * @return New cJSON object, or NULL with rep->error set.
 */
cJSON *ui_engine_get_tree(const char *id, ui_engine_report_t *rep);

/**
 * @brief Runs a widget method (scroll_to, add_point, set_active, ...).
 * @param args Method arguments (object) or NULL.
 * @return New cJSON object with method results, or NULL with rep->error set.
 */
cJSON *ui_engine_call(const char *id, const char *method, const cJSON *args,
                      ui_engine_report_t *rep);

/**
 * @brief Starts or stops an animation of widget spec.id:
 *        {id, prop, to, from?, duration?, delay?, path?, repeat?, playback?, repeat_delay?}
 *        or {id, stop: true, prop?}.
 * @return New cJSON object describing the animation, or NULL with rep->error set.
 */
cJSON *ui_engine_animate(const cJSON *spec, ui_engine_report_t *rep);

/** @brief Supported widget types, their properties, style keys, fonts and symbols. */
cJSON *ui_engine_list_widgets(void);

/** Graphics tools. Arguments follow the corresponding MCP tool schemas. */
cJSON *ui_engine_canvas_draw(const cJSON *args, ui_engine_report_t *rep);
cJSON *ui_engine_canvas_set_pixels(const cJSON *args, ui_engine_report_t *rep);
cJSON *ui_engine_image_load(const cJSON *args, ui_engine_report_t *rep);
cJSON *ui_engine_image_unload(const char *ref, ui_engine_report_t *rep);

typedef struct {
    uint8_t *data;
    size_t len;
    unsigned width;
    unsigned height;
} ui_engine_image_t;

/** Captures the active screen, a widget, or a canvas as JPEG (outside the display lock). */
esp_err_t ui_engine_screenshot(const cJSON *args, bool canvas_only,
                               ui_engine_image_t *image, ui_engine_report_t *rep);
void ui_engine_image_free(ui_engine_image_t *image);

/**
 * Captures a camera frame as JPEG (args: width, quality, hflip, vflip, show_on_screen,
 * id, parent). @p info receives a JSON description. Call without the display lock.
 */
esp_err_t ui_engine_camera_capture(const cJSON *args, ui_engine_image_t *image, cJSON **info,
                                   ui_engine_report_t *rep);

/**
 * @brief Current display geometry:
 *        {width, height, rotation, orientation, content:{x,y,w,h}, color_depth, lvgl}.
 */
cJSON *ui_engine_display_info(void);

/** Display controls, layout diagnostics, and non-consuming event polling. */
cJSON *ui_engine_display_set(const cJSON *args, ui_engine_report_t *rep);
cJSON *ui_engine_layout_report(ui_engine_report_t *rep);
cJSON *ui_engine_get_events(const cJSON *args, ui_engine_report_t *rep);

/** @brief LVGL heap usage (bytes / live blocks / failed allocations). */
void ui_engine_lv_mem_stats(size_t *used, size_t *max_used, size_t *blocks, size_t *failures);

#ifdef __cplusplus
}
#endif
