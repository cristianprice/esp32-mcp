"""Check the exact concatenated C schema strings, without an ESP-IDF build."""

import ast
import json
import pathlib
import re
import subprocess
import tempfile
import unittest


class GraphicsSchemaTests(unittest.TestCase):
    def test_graphics_tool_schemas_are_valid_json(self):
        source = pathlib.Path(__file__).resolve().parents[1] / "components/mcp_tools/tools_gfx.c"
        with tempfile.TemporaryDirectory() as temp:
            for name in ("esp_err.h", "mcp_server.h", "ui_engine.h"):
                (pathlib.Path(temp) / name).write_text("")
            text = subprocess.run(
                ["cc", "-E", "-P", "-I", temp, str(source)],
                check=True, capture_output=True, text=True,
            ).stdout
        literal = r'"(?:\\.|[^"\\])*"'
        schemas = re.findall(r"\.input_schema\s*=\s*((?:" + literal + r"\s*)+)", text)
        self.assertEqual(len(schemas), 7)
        for expression in schemas:
            schema = json.loads("".join(ast.literal_eval(s) for s in re.findall(literal, expression)))
            self.assertEqual(schema["type"], "object")
            for key in schema.get("required", []):
                self.assertIn(key, schema["properties"])
            if "ops" in schema["properties"]:
                self.assertEqual(schema["properties"]["ops"]["type"], "array")
                self.assertIn("normalized", schema["properties"])


if __name__ == "__main__":
    unittest.main()
