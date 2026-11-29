"""Test the live dispatcher without importing the MCP server or launching a helper."""
import ast
import json
from pathlib import Path
from typing import Any
import unittest
from unittest.mock import Mock


class PipelineRuntimeToolTest(unittest.TestCase):
    def setUp(self):
        source = ast.parse(Path(__file__).with_name("server.py").read_text(encoding="utf-8"))
        function = next(node for node in source.body if isinstance(node, ast.FunctionDef) and node.name == "pipeline_runtime")
        function.decorator_list = []
        self.bridge = Mock()
        scope = {"json": json, "Any": Any, "bridge": self.bridge}
        exec(compile(ast.Module(body=[function], type_ignores=[]), "server.py", "exec"), scope)
        self.call = scope["pipeline_runtime"]

    def test_runtime_status_is_explicit_and_cpu_poll_can_override(self):
        self.call("status")
        name, arguments = self.bridge.execute.call_args.args
        self.assertEqual(name, "render.pipeline.status")
        self.assertTrue(json.loads(arguments["request_json"])["runtime"])
        self.call("status", {"runtime": False, "ticket": "cpu"})
        self.assertFalse(json.loads(self.bridge.execute.call_args.args[1]["request_json"])["runtime"])

    def test_trial_forwards_identity_and_forces_gpu_transaction(self):
        request = {"ticket": "candidate", "renderer_context": 4, "expected_active_revision": "old", "frame_budget": 3}
        self.call("test", request)
        name, arguments = self.bridge.execute.call_args.args
        payload = json.loads(arguments["request_json"])
        self.assertEqual(name, "render.pipeline.test")
        self.assertTrue(payload["gpu"])
        self.assertEqual(payload["renderer_context"], 4)
        self.assertEqual(payload["expected_active_revision"], "old")
        self.assertNotIn("gpu", request)

    def test_activation_and_rollback_use_live_transport(self):
        for operation in ("activate", "rollback"):
            self.call(operation, {"ticket": "revision"})
            self.assertEqual(self.bridge.execute.call_args.args[0], "render.pipeline." + operation)

    def test_unknown_operation_and_nonfinite_values_never_send(self):
        with self.assertRaises(ValueError):
            self.call("shutdown")
        with self.assertRaises(ValueError):
            self.call("validate", {"value": float("nan")})
        self.bridge.execute.assert_not_called()


if __name__ == "__main__":
    unittest.main()
