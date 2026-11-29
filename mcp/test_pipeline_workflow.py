import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

from pipeline_workflow import PipelineWorkflowBridge


class PipelineTransportTest(unittest.TestCase):
    def helper(self, code, timeout=1):
        bridge = PipelineWorkflowBridge(executable=Path(sys.executable), timeout=timeout)
        popen = subprocess.Popen

        def start(_args, **kwargs):
            return popen([sys.executable, "-u", "-c", code], **kwargs)

        return bridge, patch("pipeline_workflow.subprocess.Popen", side_effect=start)

    def test_reuses_warm_process_and_does_not_launch_engine(self):
        bridge, launch = self.helper("import sys,json,os\nfor line in sys.stdin:\n print(json.dumps({'pid':os.getpid(),'op':json.loads(line)['op']}),flush=True)")
        with launch as popen:
            try:
                first = bridge.execute("catalog")
                second = bridge.execute("index")
                self.assertEqual(first["pid"], second["pid"])
                self.assertEqual(second["op"], "index")
                self.assertEqual(popen.call_count, 1)
                self.assertIn("--serve", popen.call_args.args[0])
                self.assertNotIn("KimPeanutEngine.exe", str(popen.call_args))
            finally:
                bridge.close()

    def test_malformed_response_closes_helper(self):
        bridge, launch = self.helper("import sys\nfor line in sys.stdin: print('invalid-json',flush=True)")
        with launch:
            with self.assertRaisesRegex(RuntimeError, "offline pipeline workflow unavailable"):
                bridge.execute("catalog")
        self.assertIsNone(bridge._process)

    def test_timeout_is_bounded_and_closes_helper(self):
        bridge, launch = self.helper("import sys,time\nsys.stdin.readline()\ntime.sleep(60)", timeout=0.05)
        start = time.monotonic()
        with launch:
            with self.assertRaises(RuntimeError):
                bridge.execute("catalog")
        self.assertLess(time.monotonic() - start, 5)
        self.assertIsNone(bridge._process)

    def test_oversize_and_nonfinite_inputs_fail_before_start(self):
        bridge = PipelineWorkflowBridge()
        with patch("pipeline_workflow.subprocess.Popen") as popen:
            with self.assertRaises(ValueError):
                bridge.execute("validate", source_overlays={"x": "x" * (1024 * 1024)})
            with self.assertRaises(ValueError):
                bridge.execute("validate", value=float("nan"))
            popen.assert_not_called()


class NativeOfflineWorkflowTest(unittest.TestCase):
    def test_focused_recipes_validate_cpu_scope(self):
        with tempfile.TemporaryDirectory(prefix="kp-rg36-recipes-") as temporary:
            bridge = PipelineWorkflowBridge(storage_root=Path(temporary))
            if not bridge.executable.exists():
                self.skipTest("build KimPeanutPipeline for native recipe integration")
            try:
                recipes = bridge.execute("recipes")["recipes"]
                cases = [(recipe, "vulkan") for recipe in recipes] + [(recipes[0], "opengl")]
                for index, (recipe, api) in enumerate(cases):
                    context = f"recipe-{index}"
                    description = bridge.execute("describe", root=recipe["root"], component=recipe["component"], context=context)
                    result = bridge.execute("validate", root=recipe["root"], context=context,
                        expected_revision=description["base_revision"], mode=recipe["mode"], graphics_api=api, compare_cold=True)
                    deadline = time.monotonic() + 20
                    while result["status"] == "local_valid_pending_graph" and time.monotonic() < deadline:
                        time.sleep(0.002)
                        result = bridge.execute("status", ticket=result["ticket"])
                    self.assertEqual(result["status"], "graph_valid", result.get("diagnostics", result))
                    self.assertTrue(result["cold_full_equivalent"])
                    trial = bridge.execute("test-recipe", ticket=result["ticket"], recipe=recipe["id"])
                    self.assertEqual(trial["status"], "cpu_valid_gpu_unverified", trial)
                    self.assertFalse(trial["gpu_ready"])
                rejected = bridge.execute("validate", root=recipe["root"], context=context,
                    expected_revision=description["base_revision"], mode="path-tracing", graphics_api="opengl")
                self.assertEqual(rejected["status"], "rejected")
            finally:
                bridge.close()

    def test_real_cli_twenty_cpu_candidates_without_restart(self):
        repository = Path(__file__).resolve().parents[1]
        executable = repository / "build/engine/runtime/render/Debug/KimPeanutPipeline.exe"
        if not executable.exists():
            self.skipTest("build KimPeanutPipeline for native protocol integration")
        with tempfile.TemporaryDirectory(prefix="kp-rg36-") as temporary:
            bridge = PipelineWorkflowBridge(storage_root=Path(temporary))
            try:
                catalog = bridge.execute("catalog")
                self.assertEqual(catalog["build_identity"], hashlib.sha256(executable.read_bytes()).hexdigest())
                description = bridge.execute("describe", root="raster.renderpipeline", component="raster/taa", context="warm")
                pid = bridge._process.pid
                self.assertIn("history_weight_scale", description["interface"]["parameters"])
                for i in range(20):
                    candidate = bridge.execute("validate", root="raster.renderpipeline", context="warm",
                        expected_revision=description["base_revision"], instance_parameters={"raster/taa": {"history_weight_scale": i / 20}}, compare_cold=i == 0)
                    deadline = time.monotonic() + 20
                    while candidate["status"] == "local_valid_pending_graph" and time.monotonic() < deadline:
                        time.sleep(0.002)
                        candidate = bridge.execute("status", ticket=candidate["ticket"])
                    self.assertEqual(candidate["status"], "graph_valid", candidate.get("diagnostics", candidate))
                    self.assertFalse(candidate["gpu_ready"])
                    self.assertEqual(candidate["source_cache"]["parsed_sources"], 0)
                    self.assertEqual(bridge._process.pid, pid)
                recipe = bridge.execute("test-recipe", ticket=candidate["ticket"], recipe="taa-history", gpu=True)
                self.assertEqual(recipe["status"], "blocked_rg4_transaction")
                self.assertEqual(recipe["captures"], [])
                other = bridge.execute("describe", root="raster.renderpipeline", component="raster/taa", context="independent")
                separate = bridge.execute("validate", root="raster.renderpipeline", context="independent",
                    expected_revision=other["base_revision"], instance_parameters={"raster/taa": {"history_weight_scale": 0.99}})
                self.assertNotEqual(candidate["candidate_revision"], separate["candidate_revision"])
                self.assertEqual(bridge.execute("status", ticket=candidate["ticket"])["status"], "graph_valid")
                self.assertEqual(bridge.execute("discard", ticket=separate["ticket"])["status"], "discarded")
            finally:
                bridge.close()


if __name__ == "__main__":
    unittest.main()
