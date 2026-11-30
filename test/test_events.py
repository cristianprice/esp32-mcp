"""Host checks for the actual bounded event-ring implementation."""

import pathlib
import subprocess
import tempfile
import unittest


class EventRingTests(unittest.TestCase):
    def test_cursors_wraparound_and_independent_readers(self):
        engine = pathlib.Path(__file__).resolve().parents[1] / "components/ui/engine"
        program = r"""
#include <assert.h>
#include "ue_event_ring.h"
int main(void) {
    ue_event_ring_t ring = {0};
    ue_event_t event = {0}, out[UE_EVENT_CAPACITY];
    uint64_t next, dropped;
    assert(ue_event_ring_read(&ring, 0, out, &next, &dropped) == 0);
    assert(next == 0 && dropped == 0);
    for (int i = 1; i <= 70; i++) {
        event.value = i;
        ue_event_ring_push(&ring, &event);
    }
    assert(ue_event_ring_read(&ring, 0, out, &next, &dropped) == 64);
    assert(next == 70 && dropped == 6);
    for (int i = 0; i < 64; i++) {
        assert(out[i].seq == (uint64_t)i + 7);
        assert(out[i].value == i + 7);
    }
    assert(ue_event_ring_read(&ring, 68, out, &next, &dropped) == 2);
    assert(out[0].seq == 69 && out[1].seq == 70 && dropped == 0);
    assert(ue_event_ring_read(&ring, 68, out, &next, &dropped) == 2);
    assert(ue_event_ring_read(&ring, 70, out, &next, &dropped) == 0);
    assert(ue_event_ring_read(&ring, 6, out, &next, &dropped) == 64 && dropped == 0);
    assert(ue_event_ring_read(&ring, 5, out, &next, &dropped) == 64 && dropped == 1);
    assert(ue_event_ring_read(&ring, 100, out, &next, &dropped) == 0);
}
"""
        with tempfile.TemporaryDirectory() as temp:
            source = pathlib.Path(temp) / "ring.c"
            executable = pathlib.Path(temp) / "ring"
            source.write_text(program)
            subprocess.run(
                ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                 "-I", str(engine), str(source), str(engine / "ue_event_ring.c"),
                 "-o", str(executable)],
                check=True, capture_output=True, text=True,
            )
            subprocess.run([str(executable)], check=True)
