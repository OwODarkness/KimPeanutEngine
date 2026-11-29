import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import engine_bridge
from engine_bridge import EngineBridge, EngineBridgeError, normalize_capture_path


class EngineBridgeContractTest(unittest.TestCase):
    def test_readiness_polls_the_game_lane_stats_request(self) -> None:
        bridge = EngineBridge()
        with patch.object(bridge, "_request", side_effect=[
            {"status": "success", "phase": "ready"},
            {"status": "pending", "request_id": 7},
            {"status": "success", "data": {"frame_number": 12}},
        ]) as request:
            result = bridge.wait_until_ready(1.0)
        self.assertEqual(result["ready_frame"], 12)
        self.assertEqual([c.args[0]["op"] for c in request.call_args_list],
                         ["startup_status", "execute", "poll"])
        self.assertEqual(request.call_args_list[1].args[0]["command"], "stats")
        self.assertEqual(request.call_args_list[2].args[0]["request_id"], 7)
        self.assertLessEqual(request.call_args_list[2].kwargs["response_timeout_seconds"], 1.0)

    def test_readiness_rejects_a_pending_response_without_a_request_id(self) -> None:
        bridge = EngineBridge()
        with patch.object(bridge, "_request", side_effect=[
            {"status": "success", "phase": "ready"}, {"status": "pending"},
        ]):
            with self.assertRaisesRegex(EngineBridgeError, "no valid pending request ID"):
                bridge.wait_until_ready(1.0)

    def test_typed_stats_use_canonical_native_names(self) -> None:
        bridge = EngineBridge()
        for kind, name in (("gpu", "stats.gpu"), ("cpu", "stats.cpu"), ("combined", "stats")):
            with self.subTest(kind=kind), patch.object(bridge, "execute", return_value={}) as execute:
                bridge.performance_stats(kind)
                execute.assert_called_once_with(name, {"json": True}, wait_for_completion=True)

    def test_screenshot_tool_routes_window_and_render_capture_separately(self) -> None:
        bridge = EngineBridge()
        path = "save/screenshots/validation/mcp-route-test.png"
        with patch.object(bridge, "execute", return_value={}) as execute:
            bridge.capture_screenshot(view="engine_window", path=path)
            execute.assert_called_once_with("window.screenshot", {"path": path}, wait_for_completion=True)
        for view in ("scene_color", "world_normal", "host_output", "live2d"):
            with self.subTest(view=view), patch.object(bridge, "execute", return_value={}) as execute:
                bridge.capture_screenshot(view=view, path=path)
                execute.assert_called_once_with("render.screenshot", {"path": path, "view": view}, wait_for_completion=True)

    def test_catalog_is_valid_json(self) -> None:
        catalog_path = Path(__file__).with_name("command_catalog.json")
        catalog = json.loads(catalog_path.read_text(encoding="utf-8"))
        self.assertEqual(catalog["catalog_version"], 2)
        self.assertEqual(catalog["engine_transport"]["default_port"], 37373)

    def test_capture_path_is_confined_to_validation_directory(self) -> None:
        self.assertEqual(
            normalize_capture_path("save/screenshots/validation/test.png"),
            "save/screenshots/validation/test.png",
        )
        with self.assertRaises(EngineBridgeError):
            normalize_capture_path("save/screenshots/validation/test.jpg")
        with self.assertRaises(EngineBridgeError):
            normalize_capture_path("save/../outside.png")

    def test_identity_reports_match_and_mismatch_explicitly(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "mcp").mkdir()
            catalog_dir = root / "mcp" / "command"
            catalog_dir.mkdir()
            (catalog_dir / "index.json").write_text(
                json.dumps({"definition_hash": "catalog-hash"}), encoding="utf-8")
            bridge = EngineBridge()
            with patch.object(engine_bridge, "REPOSITORY_ROOT", root), \
                 patch.object(bridge, "_request", return_value={
                     "status": "success", "definition_hash": "catalog-hash"}):
                self.assertEqual(bridge._query_catalog_identity_locked()["compatibility"], "match")
            with patch.object(engine_bridge, "REPOSITORY_ROOT", root), \
                 patch.object(bridge, "_request", return_value={
                     "status": "success", "definition_hash": "old-binary"}):
                self.assertEqual(bridge._query_catalog_identity_locked()["compatibility"], "mismatch")

    def test_old_endpoint_identity_stays_explicitly_unknown(self) -> None:
        bridge = EngineBridge()
        with patch.object(bridge, "_request", return_value={
            "status": "invalid_arguments", "message": "unknown operation"}):
            result = bridge._query_catalog_identity_locked()
        self.assertEqual(result["compatibility"], "unknown")


if __name__ == "__main__":
    unittest.main()
