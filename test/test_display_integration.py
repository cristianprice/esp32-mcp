"""Live rotation checks; opt in with ESP32_MCP_URL, as for graphics checks."""

import os
import time
import unittest

import test_gfx_integration as gfx


@unittest.skipUnless(os.environ.get("ESP32_MCP_URL"), "set ESP32_MCP_URL to test a device")
class DisplayIntegrationTests(unittest.TestCase):
    call = gfx.GraphicsIntegrationTests.call
    metadata = gfx.GraphicsIntegrationTests.metadata
    capture = gfx.GraphicsIntegrationTests.capture
    assert_color = gfx.GraphicsIntegrationTests.assert_color
    create = gfx.GraphicsIntegrationTests.create
    used = gfx.GraphicsIntegrationTests.used

    @classmethod
    def setUpClass(cls):
        gfx.GraphicsIntegrationTests.setUpClass.__func__(cls)
        cls.initial = cls().metadata("display_get")
        board = cls().metadata("device_info")["board"]
        cls.portrait_rotation = 0 if board["width"] <= board["height"] else 90
        cls.landscape_rotation = (cls.portrait_rotation + 270) % 360

    @classmethod
    def tearDownClass(cls):
        cls().call("display_set", {
            "rotation": cls.initial["rotation"], "brightness": cls.initial["brightness"],
            "persist": False,
        })

    def setUp(self):
        self.call("display_set", {"rotation": self.portrait_rotation, "persist": False})
        self.call("ui_clear")

    def tearDown(self):
        self.call("ui_clear")
        self.call("display_set", {"rotation": 0, "persist": False})

    def rotate(self, rotation):
        return self.metadata("display_set", {"rotation": rotation, "persist": False})

    def test_geometry_capture_and_rotated_events(self):
        self.rotate(0)
        before = self.metadata("ui_get_events")["next"]
        portrait = self.metadata("display_get")
        for rotation in (90, 180, 270, 0):
            display = self.rotate(rotation)
            expected = (portrait["height"], portrait["width"]) if rotation % 180 else (
                portrait["width"], portrait["height"],
            )
            self.assertEqual((display["width"], display["height"]), expected)
            self.assertEqual(display["rotation"], rotation)
            self.assertFalse(display["persisted"])
            image, _ = self.capture("ui_screenshot")
            self.assertEqual(image.size, expected)
            self.assertEqual(display["content"]["h"], display["height"] - display["content"]["y"])
        events = self.metadata("ui_get_events", {"since": before})
        rotated = [e for e in events["events"] if e["type"] == "display_rotated"]
        self.assertEqual([e["rotation"] for e in rotated], [90, 180, 270, 0])
        self.assertEqual(events, self.metadata("ui_get_events", {"since": before}))

    def test_aspect_fit_preserves_source_and_accepts_new_pixels(self):
        self.create(w=32, h=64, bg="#ff0000")
        self.call("canvas_draw", {"ops": [
            {"op": "rect", "x": 16, "y": 0, "w": 16, "h": 64, "color": "#00ff00"},
        ]})
        baseline = None
        for _ in range(3):
            for rotation in (self.landscape_rotation, self.portrait_rotation):
                display = self.rotate(rotation)
                image, _ = self.capture()
                self.assertLessEqual(image.width, display["content"]["w"])
                self.assertLessEqual(image.height, display["content"]["h"])
                self.assertAlmostEqual(image.width / image.height, 0.5, delta=0.01)
                self.assert_color(image, (image.width // 4, image.height // 2), (255, 0, 0))
                self.assert_color(image, (image.width * 3 // 4, image.height // 2), (0, 255, 0))
            if baseline is None:
                baseline = self.used()
            else:
                self.assertEqual(self.used(), baseline)
        self.call("canvas_draw", {"ops": [{"op": "fill", "color": "#0000ff"}]})
        self.rotate(self.landscape_rotation)
        image, _ = self.capture()
        self.assert_color(image, (image.width // 2, image.height // 2), (0, 0, 255))
        self.call("ui_clear")
        self.assertEqual(self.used(), 0)

    def test_keep_clear_and_alpha_canvas_rotation(self):
        self.create(w=80, h=40, on_rotate="keep", bg="#ff0000")
        display = self.rotate(self.landscape_rotation)
        image, _ = self.capture()
        self.assertEqual(image.size, (80, 40))
        tree = self.metadata("ui_get_tree", {"id": "canvas"})
        self.assertEqual(tree["x"], (display["width"] - 80) // 2)
        self.assert_color(image, (40, 20), (255, 0, 0))
        self.call("ui_update", {"id": "canvas", "props": {"on_rotate": "clear"}})
        display = self.rotate(self.portrait_rotation)
        image, _ = self.capture()
        self.assertEqual(image.size, (display["content"]["w"], display["content"]["h"]))
        self.assert_color(image, (40, 20), (0, 0, 0))
        self.call("ui_clear")
        self.create(w=32, h=32, format="argb8888", bg="transparent")
        self.call("canvas_set_pixels", {"w": 1, "h": 1, "scale": 32, "rows": [["#ff0000"]]})
        self.rotate(self.landscape_rotation)
        image, _ = self.capture()
        self.assert_color(image, (image.width // 2, image.height // 2), (255, 0, 0))

    def test_auto_flow_and_layout_diagnostics(self):
        self.call("ui_render", {"widgets": {
            "type": "container", "id": "layout", "w": "fill", "h": "fill", "flow": "auto",
            "children": [
                {"type": "button", "id": "one", "w": 40, "h": 40},
                {"type": "button", "id": "two", "w": 40, "h": 40},
            ],
        }})
        one = self.metadata("ui_get_tree", {"id": "one"})
        two = self.metadata("ui_get_tree", {"id": "two"})
        self.assertEqual(one["x"], two["x"])
        self.assertGreater(two["y"], one["y"])
        self.rotate(self.landscape_rotation)
        one = self.metadata("ui_get_tree", {"id": "one"})
        two = self.metadata("ui_get_tree", {"id": "two"})
        self.assertEqual(one["y"], two["y"])
        self.assertGreater(two["x"], one["x"])
        self.assertEqual(self.metadata("ui_layout_report")["issues"], [])
        self.call("ui_render", {"widgets": [
            {"type": "label", "id": "a", "text": "A long clipped label", "w": 20, "h": 10,
             "long_mode": "clip"},
            {"type": "label", "id": "b", "text": "Overlap", "w": 50, "h": 20},
            {"type": "obj", "id": "outside", "x": 1000, "w": 40, "h": 40},
            {"type": "obj", "id": "hidden", "hidden": True, "x": 2000},
        ]})
        issues = self.metadata("ui_layout_report")["issues"]
        self.assertTrue(any(e["type"] == "text_clipped" and e["id"] == "a" for e in issues), issues)
        self.assertTrue(any(e["type"] == "overlap" for e in issues), issues)
        self.assertTrue(any(e["type"] == "overflow" and e["id"] == "outside" for e in issues), issues)
        self.assertFalse(any(e["id"] == "hidden" for e in issues), issues)

    def test_input_validation_and_no_programmatic_input_events(self):
        for args in (
            {"rotation": 45}, {"rotation": 90.5}, {"rotation": "90"},
            {"brightness": -1}, {"brightness": 101}, {"brightness": 1.5},
            {"persist": "yes"}, {"orientation": "square"},
            {"rotation": 90, "orientation": "landscape"},
        ):
            self.call("display_set", args, error=True)
        for args in ({"since": -1}, {"since": 1.5}, {"since": "0"},
                     {"wait_ms": 10001}, {"wait_ms": 0.5}, {"wait_ms": "200"},
                     {"since": 9007199254740991}):
            self.call("ui_get_events", args, error=True)
        cursor = self.metadata("ui_get_events")["next"]
        self.call("ui_render", {"widgets": [
            {"type": "slider", "id": "slider", "value": 20},
            {"type": "switch", "id": "switch", "checked": False},
            {"type": "textarea", "id": "password", "password": True, "text": "not-an-event"},
        ]})
        self.call("ui_update", {"updates": [
            {"id": "slider", "props": {"value": 70}},
            {"id": "switch", "props": {"checked": True}},
        ]})
        start = time.monotonic()
        events = self.metadata("ui_get_events", {"since": cursor, "wait_ms": 200})
        self.assertGreaterEqual(time.monotonic() - start, 0.15)
        self.assertEqual(events["events"], [])
        self.assertEqual(events["next"], cursor)
