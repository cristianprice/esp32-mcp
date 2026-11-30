#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ue_internal.h"
#include "ue_gfx.h"
#include "ue_event_ring.h"
#include "ui_internal.h"

static ue_event_ring_t s_events;
static const char *const NAMES[] = {
    "clicked", "value_changed", "long_pressed", "focused", "defocused", "ready",
    "cancel", "touch", "display_rotated",
};
static const lv_event_code_t CODES[] = {
    LV_EVENT_CLICKED, LV_EVENT_VALUE_CHANGED, LV_EVENT_LONG_PRESSED,
    LV_EVENT_FOCUSED, LV_EVENT_DEFOCUSED, LV_EVENT_READY, LV_EVENT_CANCEL,
    LV_EVENT_PRESSED,
};

static void publish(ue_event_t *event)
{
    event->timestamp_ms = esp_timer_get_time() / 1000;
    ue_event_ring_push(&s_events, event);
}

static void input_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    bool supported = false;
    for (unsigned i = 0; i < sizeof(CODES) / sizeof(CODES[0]); i++) {
        supported |= code == CODES[i];
    }
    if (!supported) {
        return;
    }
    lv_obj_t *obj = lv_event_get_current_target(e);
    if (obj != lv_event_get_target(e) || !lv_indev_active()) {
        return;
    }
    ue_meta_t *meta = ue_meta(obj);
    uint32_t mask = meta ? meta->events : (1u << UE_EVENT_TOUCH);
    const char *id = meta ? meta->id : "root";
    if (!*id) {
        return;
    }
    for (unsigned i = 0; i < sizeof(CODES) / sizeof(CODES[0]); i++) {
        if (!(mask & (1u << i)) || lv_event_get_code(e) != CODES[i]) {
            continue;
        }
        ue_event_t event = {.type = i};
        strlcpy(event.id, id, sizeof(event.id));
        if (i == UE_EVENT_TOUCH || i == UE_EVENT_CLICKED || i == UE_EVENT_LONG_PRESSED) {
            lv_point_t point;
            lv_indev_get_point(lv_indev_active(), &point);
            lv_area_t area;
            lv_obj_get_coords(obj, &area);
            event.x = point.x - area.x1;
            event.y = point.y - area.y1;
            event.has_point = true;
        }
        if (i == UE_EVENT_VALUE_CHANGED) {
            if (lv_obj_check_type(obj, &lv_slider_class)) {
                event.value = lv_slider_get_value(obj);
            } else if (lv_obj_check_type(obj, &lv_arc_class)) {
                event.value = lv_arc_get_value(obj);
            } else if (lv_obj_check_type(obj, &lv_spinbox_class)) {
                event.value = lv_spinbox_get_value(obj);
            } else if (lv_obj_check_type(obj, &lv_dropdown_class)) {
                event.value = lv_dropdown_get_selected(obj);
            } else if (lv_obj_check_type(obj, &lv_roller_class)) {
                event.value = lv_roller_get_selected(obj);
            } else if (lv_obj_has_flag(obj, LV_OBJ_FLAG_CHECKABLE)) {
                event.value = lv_obj_has_state(obj, LV_STATE_CHECKED);
            } else {
                publish(&event);
                return; /* Never copy text, including passwords, into the queue. */
            }
            event.has_value = true;
        }
        publish(&event);
    }
}

void ue_events_attach(lv_obj_t *obj)
{
    ue_meta_t *meta = ue_meta(obj);
    meta->events = (1u << UE_EVENT_CLICKED) | (1u << UE_EVENT_VALUE_CHANGED) |
                   (1u << UE_EVENT_LONG_PRESSED);
    if (!strcmp(meta->w->type, "canvas")) {
        meta->events |= 1u << UE_EVENT_TOUCH;
        lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    }
    lv_obj_add_event_cb(obj, input_cb, LV_EVENT_ALL, NULL);
}

void ue_events_screen_attach(lv_obj_t *obj)
{
    lv_obj_add_event_cb(obj, input_cb, LV_EVENT_PRESSED, NULL);
}

void ue_events_apply(lv_obj_t *obj, const cJSON *node, ue_ctx_t *ctx)
{
    const cJSON *events = ue_get(node, "events");
    if (!events) {
        return;
    }
    ue_meta_t *meta = ue_meta(obj);
    if (!meta || !cJSON_IsArray(events)) {
        ue_warn(ctx, "'events' needs a widget and an array of event names");
        return;
    }
    uint32_t mask = 0;
    const cJSON *item;
    cJSON_ArrayForEach(item, events) {
        const char *name = cJSON_GetStringValue(item);
        unsigned i;
        for (i = 0; name && i < UE_EVENT_ROTATED; i++) {
            if (!strcmp(name, NAMES[i])) {
                mask |= 1u << i;
                break;
            }
        }
        if (!name || i == UE_EVENT_ROTATED) {
            ue_warn(ctx, "unknown event '%s'", name ? name : "");
        }
    }
    meta->events = mask;
    if (mask & (1u << UE_EVENT_TOUCH)) {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    }
}

void ue_events_rotation(void)
{
    ue_event_t event = {
        .type = UE_EVENT_ROTATED,
        .value = (int)lv_display_get_rotation(NULL) * 90,
        .x = lv_display_get_horizontal_resolution(NULL),
        .y = lv_display_get_vertical_resolution(NULL),
    };
    publish(&event);
}

cJSON *ui_engine_get_events(const cJSON *args, ui_engine_report_t *rep)
{
    ue_ctx_t ctx = {.rep = rep};
    const cJSON *cursor = ue_get(args, "since");
    double since_value = cursor ? cursor->valuedouble : 0;
    if (cursor && (!cJSON_IsNumber(cursor) || !isfinite(since_value) ||
                   since_value < 0 || since_value > 9007199254740991.0 ||
                   floor(since_value) != since_value)) {
        ue_fail(&ctx, "'since' must be a non-negative integer cursor");
        return NULL;
    }
    int wait = ue_gfx_int(args, "wait_ms", 0, 0, 10000, &ctx);
    if (ctx.failed) {
        return NULL;
    }
    ue_event_t *events = malloc(sizeof(*events) * UE_EVENT_CAPACITY);
    if (!events) {
        ue_fail(&ctx, "out of memory");
        return NULL;
    }
    uint64_t next = 0, dropped = 0, since = (uint64_t)since_value;
    size_t count = 0;
    int64_t deadline = esp_timer_get_time() + (int64_t)wait * 1000;
    do {
        if (!ui_lock()) {
            ue_fail(&ctx, "display busy");
            break;
        }
        count = ue_event_ring_read(&s_events, since, events, &next, &dropped);
        ui_unlock();
        if (since > next) {
            ue_fail(&ctx, "cursor is ahead of this boot; restart polling with since=0");
            break;
        }
        if (count || esp_timer_get_time() >= deadline) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20) ? pdMS_TO_TICKS(20) : 1);
    } while (true);
    cJSON *out = NULL;
    if (!ctx.failed) {
        out = cJSON_CreateObject();
        cJSON *array = cJSON_AddArrayToObject(out, "events");
        for (size_t i = 0; i < count; i++) {
            ue_event_t *event = &events[i];
            cJSON *item = cJSON_CreateObject();
            cJSON_AddNumberToObject(item, "seq", event->seq);
            cJSON_AddNumberToObject(item, "timestamp_ms", event->timestamp_ms);
            cJSON_AddStringToObject(item, "type", NAMES[event->type]);
            if (*event->id) {
                cJSON_AddStringToObject(item, "id", event->id);
            }
            if (event->has_point) {
                cJSON_AddNumberToObject(item, "x", event->x);
                cJSON_AddNumberToObject(item, "y", event->y);
            }
            if (event->has_value) {
                cJSON_AddNumberToObject(item, "value", event->value);
            }
            if (event->type == UE_EVENT_ROTATED) {
                cJSON_AddNumberToObject(item, "rotation", event->value);
                cJSON_AddNumberToObject(item, "width", event->x);
                cJSON_AddNumberToObject(item, "height", event->y);
                cJSON_AddStringToObject(item, "orientation", event->x > event->y ?
                                        "landscape" : event->x < event->y ? "portrait" : "square");
            }
            cJSON_AddItemToArray(array, item);
        }
        cJSON_AddNumberToObject(out, "next", next);
        cJSON_AddNumberToObject(out, "dropped", dropped);
    }
    free(events);
    return out;
}
