"""Device checks (requires Pillow): ESP32_MCP_URL=http://<ip>/mcp python -m unittest discover -s test."""

import base64
import io
import json
import os
import pathlib
import struct
import unittest
import urllib.request
import zlib


@unittest.skipUnless(os.environ.get("ESP32_MCP_URL"), "set ESP32_MCP_URL to test a device")
class GraphicsIntegrationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from PIL import Image
        cls.Image = Image
        cls.endpoint = os.environ["ESP32_MCP_URL"]
        cls.sequence = 0

    def call(self, name, args=None, error=False):
        type(self).sequence += 1
        body = json.dumps({
            "jsonrpc": "2.0", "id": self.sequence, "method": "tools/call",
            "params": {"name": name, "arguments": args or {}},
        }).encode()
        request = urllib.request.Request(
            self.endpoint, data=body, headers={"Content-Type": "application/json"},
        )
        with urllib.request.urlopen(request, timeout=60) as response:
            rpc = json.load(response)
        self.assertNotIn("error", rpc, rpc)
        result = rpc["result"]
        self.assertEqual(bool(result.get("isError")), error, result)
        return result

    def metadata(self, name, args=None):
        return self.call(name, args)["structuredContent"]

    def setUp(self):
        self.refs = set()
        self.call("ui_clear", {"bg_color": "#000000"})

    def tearDown(self):
        self.call("ui_clear")
        for ref in self.refs:
            self.call("canvas_unload_image", {"ref": ref})

    def create(self, **args):
        self.call("canvas_create", {"w": 64, "h": 64, "bg": "#000000", **args})

    def capture(self, name="canvas_get_image", **args):
        result = self.call(name, args)
        content = next(item for item in result["content"] if item["type"] == "image")
        self.assertEqual(content["mimeType"], "image/jpeg")
        data = base64.b64decode(content["data"], validate=True)
        image = self.Image.open(io.BytesIO(data)).convert("RGB")
        meta = result["structuredContent"]
        self.assertEqual(image.size, (meta["width"], meta["height"]))
        self.assertEqual(len(data), meta["bytes"])
        return image, data

    def assert_color(self, image, xy, expected, tolerance=35):
        actual = image.getpixel(xy)
        for a, b in zip(actual, expected):
            self.assertLessEqual(abs(a - b), tolerance, (xy, actual, expected))

    def source(self, color, fmt="PNG", size=(32, 32)):
        image = self.Image.new("RGBA" if fmt == "PNG" else "RGB", size, color)
        data = io.BytesIO()
        image.save(data, format=fmt)
        return base64.b64encode(data.getvalue()).decode()

    def load(self, name, src):
        self.call("canvas_load_image", {"name": name, "src": src})
        self.refs.add(name)

    def used(self):
        return self.metadata("ui_list_widgets")["graphics"]["used_bytes"]

    def test_draw_capture_crop_and_downscale(self):
        self.create()
        self.call("canvas_draw", {"ops": [
            {"op": "rect", "x": 0, "y": 0, "w": 32, "h": 64, "color": "#ff0000"},
            {"op": "rect", "x": 32, "y": 0, "w": 32, "h": 64, "color": "#00ff00"},
        ]})
        image, _ = self.capture()
        self.assert_color(image, (12, 32), (255, 0, 0))
        self.assert_color(image, (48, 32), (0, 255, 0))
        crop, _ = self.capture(x=32, y=0, w=32, h=64, max_height=16)
        self.assertEqual(crop.size, (8, 16))
        self.assert_color(crop, (4, 8), (0, 255, 0))
        screen, _ = self.capture("ui_screenshot")
        display = self.metadata("device_info")["display"]
        self.assertEqual(screen.size, (display["width"], display["height"]))
        self.call("ui_update", {"id": "canvas", "props": {"w": 32, "h": 16}})
        resized, _ = self.capture()
        self.assertEqual(resized.size, (32, 16))

    def test_pixels_raw_palette_rows_and_alpha(self):
        self.create(format="argb8888", bg="transparent")
        self.call("canvas_set_pixels", {
            "w": 2, "h": 1, "scale": 16, "format": "rgb565",
            "data": base64.b64encode(b"\x00\xf8\xe0\x07").decode(),
        })
        self.call("canvas_set_pixels", {
            "x": 0, "y": 16, "scale": 16, "palette": ["#0000ff", "#ffffff"],
            "rows": [[0, 1]],
        })
        self.call("canvas_set_pixels", {
            "x": 0, "y": 32, "w": 2, "h": 1, "scale": 16,
            "palette": ["#ffff00", "#00ffff"], "indices_str": "01",
        })
        self.call("canvas_set_pixels", {
            "x": 32, "y": 0, "w": 1, "h": 1, "scale": 16, "format": "rgba8888",
            "data": base64.b64encode(bytes((255, 0, 0, 128))).decode(),
        })
        self.call("canvas_set_pixels", {
            "x": 32, "y": 16, "w": 1, "h": 1, "scale": 16, "pixels": ["#ffff00"],
        })
        self.call("canvas_set_pixels", {
            "x": 48, "y": 16, "w": 1, "h": 1, "scale": 16,
            "palette": ["#ff00ff"], "indices": [0],
        })
        self.call("canvas_set_pixels", {
            "scale": 16, "points": [{"x": 48, "y": 32, "color": "#00ffff"}],
        })
        self.call("canvas_set_pixels", {
            "x": 32, "y": 32, "w": 1, "h": 1, "scale": 16, "format": "rgb888",
            "data": base64.b64encode(bytes((0, 255, 0))).decode(),
        })
        self.call("canvas_set_pixels", {
            "x": 32, "y": 48, "w": 1, "h": 1, "scale": 16, "format": "l8",
            "data": base64.b64encode(bytes((128,))).decode(),
        })
        image, _ = self.capture()
        for xy, color in (
            ((8, 8), (255, 0, 0)), ((24, 8), (0, 255, 0)),
            ((8, 24), (0, 0, 255)), ((24, 24), (255, 255, 255)),
            ((8, 40), (255, 255, 0)), ((24, 40), (0, 255, 255)),
            ((40, 8), (128, 0, 0)), ((40, 24), (255, 255, 0)),
            ((56, 24), (255, 0, 255)), ((56, 40), (0, 255, 255)),
            ((40, 40), (0, 255, 0)), ((40, 56), (128, 128, 128)),
        ):
            self.assert_color(image, xy, color)
        self.call("canvas_draw", {"ops": [{"op": "clear", "color": "transparent"}]})
        image, _ = self.capture()
        self.assert_color(image, (8, 8), (0, 0, 0))

    def test_named_image_replacement_and_unload_preserve_widget_sources(self):
        self.load("asset", self.source((255, 0, 0, 255)))
        self.call("ui_render", {"widgets": {"type": "image", "id": "old", "ref": "asset"}})
        self.load("asset", self.source((0, 0, 255, 255)))
        self.call("ui_render", {"mode": "append", "widgets": {
            "type": "image", "id": "new", "ref": "asset", "x": 40,
        }})
        self.call("canvas_unload_image", {"ref": "asset"})
        self.refs.remove("asset")
        old, _ = self.capture("ui_screenshot", id="old")
        new, _ = self.capture("ui_screenshot", id="new")
        self.assert_color(old, (16, 16), (255, 0, 0))
        self.assert_color(new, (16, 16), (0, 0, 255))
        self.call("ui_update", {"id": "old", "props": {"ref": "asset"}}, error=True)

    def test_png_jpeg_bmp_decode_and_canvas_image_transform(self):
        self.create()
        for fmt in ("PNG", "JPEG", "BMP"):
            with self.subTest(format=fmt):
                self.load("codec", self.source((0, 255, 0), fmt))
                self.call("canvas_draw", {"ops": [
                    {"op": "clear", "color": "#000000"},
                    {"op": "image", "ref": "codec", "x": 0, "y": 0, "w": 64, "h": 64},
                ]})
                image, _ = self.capture()
                self.assert_color(image, (32, 32), (0, 255, 0))
        self.load("codec", self.source((255, 0, 0, 128)))
        self.call("canvas_draw", {"ops": [
            {"op": "clear", "color": "#000000"},
            {"op": "image", "ref": "codec", "w": 64, "h": 64},
        ]})
        image, _ = self.capture()
        self.assert_color(image, (32, 32), (128, 0, 0))

    def test_png_decode_releases_decoder_scratch(self):
        src = self.source((0, 255, 0, 255))
        baseline = None
        for i in range(16):
            self.load("scratch", src)
            self.call("ui_render", {"widgets": {"type": "image", "id": "img", "ref": "scratch"}})
            self.call("ui_clear")
            self.call("canvas_unload_image", {"ref": "scratch"})
            self.refs.remove("scratch")
            self.assertEqual(self.used(), 0)
            used = self.metadata("device_info")["memory"]["ui_heap"]["used"]
            if i == 2:
                baseline = used
        self.assertLessEqual(used, baseline + 2048)

    def test_complex_gradients_and_normalized_geometry(self):
        self.create()
        for gradient in (
            {"type": "linear", "x1": 0, "y1": 0, "x2": 64, "y2": 64},
            {"type": "conical", "cx": 32, "cy": 32, "start": 0, "end": 360},
            {"type": "vertical"},
        ):
            self.call("canvas_draw", {"ops": [{
                "op": "rect", "w": 64, "h": 64,
                "gradient": {**gradient, "stops": ["#ff0000", "#0000ff"]},
            }]})
            image, _ = self.capture()
            self.assertEqual(image.size, (64, 64))
        self.call("canvas_draw", {"normalized": True, "ops": [
            {"op": "rect", "x": 0.5, "y": 0.5, "w": 0.5, "h": 0.5, "color": "#00ff00"},
        ]})
        image, _ = self.capture()
        self.assert_color(image, (48, 48), (0, 255, 0))

    def test_rejects_bad_data_without_leaking_graphics_buffers(self):
        self.create()
        baseline = self.used()
        self.call("canvas_load_image", {"name": "broken", "src": "not-base64"}, error=True)
        self.call("canvas_draw", {"ops": [{"op": "unknown"}]}, error=True)
        self.call("canvas_draw", {"ops": [{"op": "polygon", "points": [[0, 0]]}]}, error=True)
        self.call("canvas_set_pixels", {"w": 2, "h": 2, "pixels": ["red"]}, error=True)
        self.call("canvas_set_pixels", {"points": [42]}, error=True)
        self.call("canvas_set_pixels", {
            "w": 1, "h": 1, "palette": ["red"], "indices": [2],
        }, error=True)
        self.call("canvas_get_image", {"x": 64}, error=True)
        self.call("ui_update", {"id": "canvas", "props": {"w": 2049}}, error=True)
        width, height = 3000, 1
        header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
        chunk = b"IHDR" + header
        png = b"\x89PNG\r\n\x1a\n" + struct.pack(">I", len(header)) + chunk
        png += struct.pack(">I", zlib.crc32(chunk))
        self.call("canvas_load_image", {
            "name": "oversized", "src": base64.b64encode(png).decode(),
        }, error=True)
        # Rejected draw operations may release the retained canvas display list.
        self.assertLessEqual(self.used(), baseline)
        image, _ = self.capture()
        self.assertEqual(image.size, (64, 64))

    def test_repeated_capture_and_delete_release_pixels(self):
        self.assertEqual(self.used(), 0)
        for _ in range(12):
            self.create()
            baseline = self.used()
            self.capture(max_width=32)
            self.assertEqual(self.used(), baseline)
            self.call("ui_delete", {"id": "canvas"})
            self.assertEqual(self.used(), 0)

    def test_shape_and_gradient_showcase(self):
        self.call("canvas_draw", {"w": 320, "h": 240, "bg": "#101820", "ops": [
            {"op": "rect", "x": 8, "y": 8, "w": 148, "h": 70, "radius": 12,
             "gradient": {"type": "horizontal", "stops": ["#ff6600", "#ffcc44"]}},
            {"op": "circle", "x": 234, "y": 44, "r": 34,
             "gradient": {"type": "radial", "cx": 34, "cy": 34, "r": 34,
                          "stops": ["#ffffff", "#1982ff"]}},
            {"op": "triangle", "points": [[12, 150], [72, 90], [130, 150]], "color": "#36d399"},
            {"op": "polygon", "points": [[145, 110], [180, 90], [214, 110],
                                          [204, 150], [155, 150]], "color": "#aa66ee"},
            {"op": "ellipse", "x": 268, "y": 124, "rx": 35, "ry": 20,
             "fill": False, "color": "#ffdd44", "border_width": 3},
            {"op": "arc", "x": 43, "y": 195, "r": 26, "start": 30, "end": 300,
             "width": 5, "color": "#00ccff"},
            {"op": "bezier", "points": [[82, 214], [116, 145], [168, 240], [204, 174]],
             "width": 3, "color": "#ff7755"},
            {"op": "polyline", "points": [[220, 200], [245, 180], [267, 214], [300, 184]],
             "color": "#77ee88", "width": 3},
            {"op": "text", "x": 16, "y": 29, "text": "ESP32 graphics", "font_size": 18,
             "color": "#151515", "w": 146, "h": 30},
            {"op": "pixel", "x": 0, "y": 0, "normalized": True, "color": "#ffffff"},
        ]})
        image, data = self.capture()
        self.assertEqual(image.size, (320, 240))
        self.assert_color(image, (72, 122), (54, 211, 153))
        self.assert_color(image, (180, 120), (170, 102, 238))
        if os.environ.get("ESP32_GFX_ARTIFACTS"):
            directory = pathlib.Path(os.environ["ESP32_GFX_ARTIFACTS"])
            directory.mkdir(parents=True, exist_ok=True)
            (directory / "canvas-showcase.jpg").write_bytes(data)


if __name__ == "__main__":
    unittest.main()
