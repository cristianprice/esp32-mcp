#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define UE_EVENT_CAPACITY 64

typedef enum {
    UE_EVENT_CLICKED, UE_EVENT_VALUE_CHANGED, UE_EVENT_LONG_PRESSED,
    UE_EVENT_FOCUSED, UE_EVENT_DEFOCUSED, UE_EVENT_READY, UE_EVENT_CANCEL,
    UE_EVENT_TOUCH, UE_EVENT_ROTATED, UE_EVENT_COUNT,
} ue_event_type_t;

typedef struct {
    uint64_t seq;
    int64_t timestamp_ms;
    char id[32];
    ue_event_type_t type;
    int32_t x, y, value;
    bool has_point, has_value;
} ue_event_t;

typedef struct {
    ue_event_t entries[UE_EVENT_CAPACITY];
    uint64_t last;
} ue_event_ring_t;

/* Callers serialize access. since is exclusive; reads never consume entries. */
void ue_event_ring_push(ue_event_ring_t *ring, const ue_event_t *event);
size_t ue_event_ring_read(const ue_event_ring_t *ring, uint64_t since,
                          ue_event_t *out, uint64_t *next, uint64_t *dropped);
