"""Live board capability checks; opt in with ESP32_MCP_URL."""

import json
import os
import unittest
import urllib.request


@unittest.skipUnless(os.environ.get("ESP32_MCP_URL"), "set ESP32_MCP_URL to test a device")
class BoardIntegrationTests(unittest.TestCase):
    def rpc(self, method, params=None, error=False):
        body = json.dumps({
            "jsonrpc": "2.0", "id": 1, "method": method, "params": params or {},
        }).encode()
        request = urllib.request.Request(
            os.environ["ESP32_MCP_URL"], data=body,
            headers={"Content-Type": "application/json"},
        )
        with urllib.request.urlopen(request, timeout=30) as response:
            result = json.load(response)
        if error:
            self.assertIn("error", result, result)
            return result["error"]
        self.assertNotIn("error", result, result)
        return result["result"]

    def call(self, name, args=None):
        result = self.rpc("tools/call", {"name": name, "arguments": args or {}})
        self.assertFalse(result.get("isError"), result)
        return result["structuredContent"]

    def test_camera_tools_follow_board_capability(self):
        info = self.call("device_info")
        tools = {tool["name"] for tool in self.rpc("tools/list")["tools"]}
        for name in ("camera_capture", "camera_status"):
            self.assertEqual(name in tools, info["board"]["camera"])
        if not info["board"]["camera"]:
            result = self.rpc("tools/call", {"name": "camera_capture", "arguments": {}}, error=True)
            self.assertEqual(result["code"], -32602)

    def test_s3_binary_backlight_reports_actual_level(self):
        if self.call("device_info")["board"]["name"] != "waveshare_s3_lcd7":
            self.skipTest("requires the S3 CH422G backlight")
        initial = self.call("display_get")["brightness"]
        try:
            for requested, actual in ((0, 0), (1, 100), (50, 100), (100, 100)):
                with self.subTest(requested=requested):
                    result = self.call("display_set", {"brightness": requested, "persist": False})
                    self.assertEqual(result["brightness"], actual)
                    self.assertEqual(self.call("display_get")["brightness"], actual)
        finally:
            self.call("display_set", {"brightness": initial, "persist": False})
