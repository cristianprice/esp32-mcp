"""Validate the exact C schemas for display tools."""

import ast
import json
import pathlib
import re
import subprocess
import tempfile
import unittest


class DisplaySchemaTests(unittest.TestCase):
    def test_display_schemas(self):
        root = pathlib.Path(__file__).resolve().parents[1] / "components/mcp_tools"
        literal = r'"(?:\\.|[^"\\])*"'
        with tempfile.TemporaryDirectory() as temp:
            for name in ("esp_err.h", "mcp_server.h", "ui_engine.h"):
                (pathlib.Path(temp) / name).write_text("")
            for filename, count in (("tools_display.c", 3),):
                with self.subTest(filename=filename):
                    text = subprocess.run(
                        ["cc", "-E", "-P", "-I", temp, str(root / filename)],
                        check=True, capture_output=True, text=True,
                    ).stdout
                    schemas = re.findall(
                        r"\.input_schema\s*=\s*((?:" + literal + r"\s*)+)", text,
                    )
                    self.assertEqual(len(schemas), count)
                    for expression in schemas:
                        schema = json.loads("".join(
                            ast.literal_eval(s) for s in re.findall(literal, expression)
                        ))
                        self.assertEqual(schema["type"], "object")
                        self.assertIsInstance(schema["properties"], dict)
