#include "ue_event_ring.h"

void ue_event_ring_push(ue_event_ring_t *ring, const ue_event_t *event)
{
    uint64_t seq = ++ring->last;
    ring->entries[(seq - 1) % UE_EVENT_CAPACITY] = *event;
    ring->entries[(seq - 1) % UE_EVENT_CAPACITY].seq = seq;
}

size_t ue_event_ring_read(const ue_event_ring_t *ring, uint64_t since,
                          ue_event_t *out, uint64_t *next, uint64_t *dropped)
{
    uint64_t oldest = ring->last > UE_EVENT_CAPACITY ?
                      ring->last - UE_EVENT_CAPACITY : 0;
    *next = ring->last;
    *dropped = since < oldest ? oldest - since : 0;
    if (since < oldest) {
        since = oldest;
    }
    size_t n = 0;
    while (since < ring->last) {
        out[n++] = ring->entries[since++ % UE_EVENT_CAPACITY];
    }
    return n;
}
