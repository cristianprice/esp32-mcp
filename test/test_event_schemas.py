"""Validate the event tool's actual compiled JSON schema."""

import ast
import json
import pathlib
import re
import subprocess
import tempfile
import unittest


class EventSchemaTests(unittest.TestCase):
    def test_event_schema(self):
        source = pathlib.Path(__file__).resolve().parents[1] / "components/mcp_tools/tools_events.c"
        with tempfile.TemporaryDirectory() as temp:
            for name in ("esp_err.h", "mcp_server.h", "ui_engine.h"):
                (pathlib.Path(temp) / name).write_text("")
            text = subprocess.run(
                ["cc", "-E", "-P", "-I", temp, str(source)],
                check=True, capture_output=True, text=True,
            ).stdout
        literal = r'"(?:\\.|[^"\\])*"'
        schemas = re.findall(r"\.input_schema\s*=\s*((?:" + literal + r"\s*)+)", text)
        self.assertEqual(len(schemas), 1)
        schema = json.loads("".join(
            ast.literal_eval(s) for s in re.findall(literal, schemas[0])
        ))
        self.assertEqual(schema["properties"]["wait_ms"]["maximum"], 10000)
