"""Reversible per-orientation properties on a live MCP display."""

import os
import unittest

import test_display_integration as display
import test_gfx_integration as gfx


@unittest.skipUnless(os.environ.get("ESP32_MCP_URL"), "set ESP32_MCP_URL to test a device")
class ResponsiveIntegrationTests(unittest.TestCase):
    call = gfx.GraphicsIntegrationTests.call
    metadata = gfx.GraphicsIntegrationTests.metadata
    capture = gfx.GraphicsIntegrationTests.capture
    assert_color = gfx.GraphicsIntegrationTests.assert_color
    setUp = display.DisplayIntegrationTests.setUp
    tearDown = display.DisplayIntegrationTests.tearDown
    rotate = display.DisplayIntegrationTests.rotate

    @classmethod
    def setUpClass(cls):
        display.DisplayIntegrationTests.setUpClass.__func__(cls)

    @classmethod
    def tearDownClass(cls):
        display.DisplayIntegrationTests.tearDownClass.__func__(cls)

    def test_sizes_styles_text_and_default_flags_restore(self):
        self.call("ui_render", {"widgets": {
            "type": "container", "id": "layout", "w": "fill", "h": "fill",
            "flow": "auto", "gap": 8, "style": {"pad_left": 4, "pad_right": 12},
            "landscape": {"style": {"pad_all": 16}},
            "children": [
                {"type": "button", "id": "first", "text": "BASE", "w": "50%", "h": 50,
                 "style": {"bg_color": "#ff0000", "bg_opa": 255},
                 "landscape": {"text": "WIDE", "w": 120,
                               "style": {"bg_color": "#0040ff"}}},
                {"type": "label", "id": "note", "text": "Portrait only",
                 "landscape": {"hidden": True}},
            ],
        }})
        baseline = self.metadata("ui_get_tree", {"id": "first"})["w"]
        for rotation in (270, 0, 90, 180, 270, 0):
            self.rotate((rotation + self.portrait_rotation) % 360)
            wide = bool(rotation % 180)
            first = self.metadata("ui_get_tree", {"id": "first"})
            note = self.metadata("ui_get_tree", {"id": "note"})
            self.assertEqual(first["text"], "WIDE" if wide else "BASE")
            self.assertEqual(first["w"], 120 if wide else baseline)
            self.assertEqual(note.get("hidden", False), wide)
            image, _ = self.capture("ui_screenshot", id="first")
            self.assert_color(image, (25, 6), (0, 64, 255) if wide else (255, 0, 0))

    def test_updates_replace_overrides_without_resetting_unrelated_values(self):
        self.call("ui_render", {"widgets": [
            {"type": "label", "id": "caption", "text": "BASE",
             "landscape": {"text": "WIDE"}},
            {"type": "slider", "id": "level", "y": 70, "value": 10,
             "landscape": {"style": {"pad_left": 12}}},
            {"type": "label", "id": "implicit", "y": 120,
             "landscape": {"text": "ONLY WIDE"}},
        ]})
        self.rotate(self.landscape_rotation)
        self.call("ui_update", {"id": "caption", "props": {"text": "UPDATED"}})
        self.call("ui_update", {"id": "level", "props": {"value": 73}})
        self.assertEqual(self.metadata("ui_get_tree", {"id": "caption"})["text"], "WIDE")
        self.rotate(self.portrait_rotation)
        self.assertEqual(self.metadata("ui_get_tree", {"id": "caption"})["text"], "UPDATED")
        self.assertEqual(self.metadata("ui_get_tree", {"id": "level"})["value"], 73)
        self.assertEqual(self.metadata("ui_get_tree", {"id": "implicit"})["text"], "")
        self.rotate(self.landscape_rotation)
        self.call("ui_update", {"id": "caption", "props": {"landscape": {}}})
        self.assertEqual(self.metadata("ui_get_tree", {"id": "caption"})["text"], "UPDATED")
        self.call("ui_update", {"id": "caption", "props": {"portrait": {"text": "NARROW"}}})
        self.rotate(self.portrait_rotation)
        self.assertEqual(self.metadata("ui_get_tree", {"id": "caption"})["text"], "NARROW")
        self.rotate(self.landscape_rotation)
        self.assertEqual(self.metadata("ui_get_tree", {"id": "caption"})["text"], "UPDATED")
        self.assertEqual(self.metadata("ui_get_tree", {"id": "level"})["value"], 73)

    def test_grid_templates_and_cells_are_owned_across_rotations(self):
        children = [
            {"type": "obj", "id": f"cell{i}",
             "cell": {"col": i % 2, "row": i // 2},
             "landscape": {"cell": {"col": i, "row": 0}}}
            for i in range(3)
        ]
        node = {
            "type": "container", "id": "grid", "w": "fill", "h": "fill",
            "grid": {"cols": ["1fr", "1fr"], "rows": ["1fr", "1fr"]},
            "landscape": {"grid": {"cols": ["1fr", "1fr", "1fr"], "rows": ["1fr"]}},
            "children": children,
        }
        self.call("ui_render", {"widgets": node})
        for _ in range(4):
            self.rotate(self.landscape_rotation)
            first = self.metadata("ui_get_tree", {"id": "cell0"})
            last = self.metadata("ui_get_tree", {"id": "cell2"})
            self.assertEqual(first["y"], last["y"])
            self.assertGreater(last["x"], first["x"])
            self.rotate(self.portrait_rotation)
            first = self.metadata("ui_get_tree", {"id": "cell0"})
            last = self.metadata("ui_get_tree", {"id": "cell2"})
            self.assertEqual(first["x"], last["x"])
            self.assertGreater(last["y"], first["y"])
        self.call("ui_render", {"widgets": {
            "type": "container", "id": "auto", "flow": "auto", "w": "fill", "h": "fill",
            "landscape": {"grid": {"cols": ["1fr", "1fr"], "rows": ["1fr"]}},
            "children": [
                {"type": "obj", "id": "left", "w": 40, "h": 40, "cell": {"col": 0}},
                {"type": "obj", "id": "right", "w": 40, "h": 40, "cell": {"col": 1}},
            ],
        }})
        self.rotate(self.landscape_rotation)
        self.rotate(self.portrait_rotation)
        left = self.metadata("ui_get_tree", {"id": "left"})
        right = self.metadata("ui_get_tree", {"id": "right"})
        self.assertEqual(left["x"], right["x"])
        self.assertGreater(right["y"], left["y"])

    def test_invalid_overrides_are_rejected_before_replacing_widgets(self):
        self.call("ui_render", {"widgets": {"type": "label", "id": "stay", "text": "KEEP"}})
        for patch in (
            {"type": "label", "landscape": []},
            {"type": "label", "landscape": {"id": "renamed"}},
            {"type": "image", "landscape": {"ref": "missing"}},
            {"type": "canvas", "landscape": {"w": 100}},
            {"type": "canvas", "landscape": {"styles": {"main": {"width": 100}}}},
            {"type": "label", "landscape": {"style": {"imaginary_style": 42}}},
            {"type": "label", "landscape": {"text": "x" * 17000}},
        ):
            self.call("ui_render", {"widgets": patch}, error=True)
            self.assertEqual(self.metadata("ui_get_tree", {"id": "stay"})["text"], "KEEP")
        self.call("ui_update", {"id": "stay", "props": {"portrait": []}}, error=True)
        self.assertEqual(self.metadata("ui_get_tree", {"id": "stay"})["text"], "KEEP")

    def test_canvas_uses_parent_and_policy_overrides_without_erasing_pixels(self):
        self.call("ui_render", {"widgets": {
            "type": "container", "id": "frame", "w": "fill", "h": "fill",
            "style": {"pad_all": 0},
            "landscape": {"w": 300, "h": 200},
            "children": [
                {"type": "canvas", "id": "art", "w": 40, "h": 80,
                 "portrait": {"on_rotate": "scale"}, "landscape": {"on_rotate": "keep"}},
            ],
        }})
        self.call("canvas_draw", {"id": "art", "ops": [{"op": "fill", "color": "#ff0000"}]})
        self.rotate(self.landscape_rotation)
        image, _ = self.capture(id="art")
        self.assertEqual(image.size, (40, 80))
        self.assert_color(image, (20, 40), (255, 0, 0))
        frame = self.metadata("ui_get_tree", {"id": "frame"})
        self.assertEqual((frame["w"], frame["h"]), (300, 200))
        self.rotate(self.portrait_rotation)
        image, _ = self.capture(id="art")
        self.assertAlmostEqual(image.width / image.height, 0.5, delta=0.01)
        self.assertGreater(image.height, 200)
        self.assert_color(image, (image.width // 2, image.height // 2), (255, 0, 0))

    def test_repeated_replacement_releases_responsive_buffers(self):
        readings = []
        for i in range(24):
            self.call("ui_render", {"widgets": {
                "type": "label", "id": "test", "text": "PORTRAIT",
                "landscape": {"text": "LANDSCAPE",
                              "style": {"pad_all": 12, "text_color": "#8866ff"},
                              "styles": {"main:pressed": {"text_color": "#ffffff"}}},
            }})
            self.rotate(self.landscape_rotation)
            self.rotate(self.portrait_rotation)
            self.call("ui_update", {"id": "test", "props": {"landscape": {}}})
            self.call("ui_clear")
            if i >= 8:
                readings.append(self.metadata("device_info")["memory"]["ui_heap"]["used"])
        self.assertLessEqual(max(readings) - min(readings), 1024, readings)
