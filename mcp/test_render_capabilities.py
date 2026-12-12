"""Exercise profile selection and verification without opening an engine session."""

import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import engine_bridge
from engine_bridge import EngineBridge, EngineBridgeError
from pipeline_workflow import PipelineWorkflowBridge
from render_capabilities import PROFILES, RenderProfile, check_render, resolve_launch


def describe(profile="rtgi", **changes):
    recipe = PROFILES[profile]
    capabilities = {
        "schema": "render.capabilities.v1", "frame_valid": True, "frame": 123,
        "root": recipe["pipeline"], "api": "Vulkan",
        "features": {key: {"active": value} for key, value in recipe["expect"].items()},
    }
    capabilities.update(changes)
    return {"status": "success", "data": {"lab": {"capabilities": capabilities}}}


class RenderCapabilitiesTest(unittest.TestCase):
    def assert_rejected(self, response, profile="rtgi"):
        result = check_render(response, profile)
        self.assertEqual(result["status"], "error")
        self.assertIs(result["verified"], False)

    def test_profiles_match_native_features_and_case_insensitive_api(self):
        names = {"rtgi", "path_tracing", "screen_gi", "raster", "ray_query_shadows",
                 "transparency", "water_tank", "underwater", "many_lights", "many_lights_rt",
                 "particles", "candle_dungeon_particles"}
        self.assertEqual({profile.value for profile in RenderProfile}, set(PROFILES))
        for name in sorted(names):
            recipe = PROFILES[name]
            self.assertNotRegex(recipe["display_name"] + " " + recipe["purpose"], r"\bGI\d+\b")
            self.assertTrue(recipe["expect"])
            for api in recipe["apis"]:
                with self.subTest(profile=name, api=api):
                    result = check_render(describe(name, api=api.upper()), name)
                    self.assertEqual(result["status"], "success")
                    self.assertIs(result["verified"], True)

    def test_profile_roots_exist_in_the_native_pipeline_index(self):
        with tempfile.TemporaryDirectory() as folder:
            workflow = PipelineWorkflowBridge(storage_root=Path(folder))
            if not workflow.executable.exists():
                self.skipTest("build KimPeanutPipeline for native profile discovery")
            try:
                index = workflow.execute("index")
                roots = {Path(root["source"]): index["documents"][root["source"]]["id"]
                         for root in index["roots"]}
                for recipe in PROFILES.values():
                    source = workflow.repository / "asset" / recipe["pipeline"]
                    self.assertIn(source, roots)
                    self.assertNotRegex(roots[source], r"^gi\d")
                self.assertEqual(roots[workflow.repository / "asset" / PROFILES["rtgi"]["pipeline"]], "aurora_gi")
            finally:
                workflow.close()

    def test_discovery_without_a_profile_reports_observations_without_claiming_a_match(self):
        response = describe()
        result = check_render(response, None)
        self.assertEqual(result["status"], "success")
        self.assertIsNone(result["verified"])
        self.assertEqual(result["observed"], response["data"]["lab"]["capabilities"])
        self.assert_rejected(response, "unknown")

    def test_rejects_missing_old_or_invalid_frame_evidence(self):
        old = {"status": "success", "data": {"lab": {"available": True, "mode": "hybrid_ray_query"}}}
        for response in ({}, old, describe(schema="render.capabilities.v0"), describe(frame_valid=False),
                         describe(frame_valid=1), describe(features={}), describe(features={"rtgi": True}),
                         {**describe(), "status": "failed"}):
            with self.subTest(response=response):
                self.assert_rejected(response)

    def test_wrong_pipeline_or_api_cannot_verify_the_requested_profile(self):
        asset = Path(__file__).resolve().parents[1] / "asset"
        source = asset / PROFILES["rtgi"]["pipeline"]
        self.assertTrue(check_render(describe(root=source.as_posix()), "rtgi")["verified"])
        self.assert_rejected(describe(root=str(asset / "other" / "asset" / PROFILES["rtgi"]["pipeline"])))
        self.assert_rejected(describe(root="other/" + PROFILES["rtgi"]["pipeline"]))
        self.assert_rejected(describe(api="opengl"))

    def test_rtgi_requires_active_world_gi_even_if_screen_gi_and_shadows_run(self):
        response = describe()
        features = response["data"]["lab"]["capabilities"]["features"]
        features["screen_gi"] = features["ray_query_shadows"] = {"active": True}
        features["rtgi"] = {"active": False, "gi_requested_mode": 3, "gi_effective_mode": 2,
                            "gi_fallback_reason": 3, "world_query": False}
        self.assert_rejected(response)

    def test_unknown_and_boolean_lookalikes_cannot_verify_enabled_or_disabled_features(self):
        for name in ("rtgi", "raster"):
            for feature, expected in PROFILES[name]["expect"].items():
                for value in (None, not expected, int(expected), str(expected).lower()):
                    with self.subTest(name=name, feature=feature, value=value):
                        response = describe(name)
                        response["data"]["lab"]["capabilities"]["features"][feature]["active"] = value
                        self.assert_rejected(response, name)

    def test_resolve_preserves_explicit_scene_and_unrelated_options(self):
        args = ["--vsync", "off"]
        level, options = resolve_launch("rtgi", "scene3d", "vulkan", "level/gi5_thin_wall.level", args)
        self.assertEqual(level, "level/gi5_thin_wall.level")
        self.assertEqual(args, ["--vsync", "off"])
        self.assertEqual(options[options.index("--vsync") + 1], "off")
        self.assertEqual(options[options.index("--render-pipeline") + 1], "pipeline/gi5.renderpipeline")
        self.assertIn("--disable-path-tracing", options)
        self.assertNotIn("--disable-ray-tracing", options)
        level, _ = resolve_launch("underwater", "scene3d", "opengl", "level/custom.level", None)
        self.assertEqual(level, "level/custom.level")

    def test_rejects_unknown_profiles_incompatible_modes_apis_and_conflicting_flags(self):
        for profile, mode, api, args in (
            ("unknown", "scene3d", "vulkan", None),
            ("raster", "audio-player", "vulkan", None),
            ("rtgi", "scene3d", "opengl", None),
            ("rtgi", "scene3d", "vulkan", ["--disable-ray-tracing"]),
            ("path_tracing", "scene3d", "vulkan", ["--disable-path-tracing"]),
            ("raster", "scene3d", "vulkan", ["--render-pipeline", "pipeline/gi5.renderpipeline"]),
            ("raster", "scene3d", "vulkan", ["--render-pipeline=pipeline/gi5.renderpipeline"]),
            ("raster", "scene3d", "vulkan", ["--mode", "audio-player"]),
            ("raster", "scene3d", "vulkan", ["--graphics-api", "opengl"]),
            ("raster", "scene3d", "vulkan", ["--startup-level", "level/custom.level"]),
        ):
            with self.subTest(profile=profile, mode=mode, api=api, args=args), self.assertRaises(ValueError):
                resolve_launch(profile, mode, api, None, args)

    def test_bridge_expands_profile_once_and_preserves_it_on_restart(self):
        with (
            tempfile.TemporaryDirectory() as folder,
            patch.object(engine_bridge, "REPOSITORY_ROOT", Path(folder)),
            patch.object(engine_bridge.subprocess, "Popen") as spawn,
        ):
            executable = Path(folder) / "KimPeanutEngine.exe"
            executable.touch()
            spawn.return_value.poll.return_value = None
            bridge = EngineBridge()
            with self.assertRaises(EngineBridgeError):
                bridge.launch(executable=str(executable), render_profile="rtgi", graphics_api="opengl")
            spawn.assert_not_called()
            status = bridge.launch(executable=str(executable), render_profile="underwater",
                                   extra_args=["--vsync", "off"])
            self.assertEqual(status["startup_state"], "starting")
            self.assertFalse(status["ready"])
            self.assertEqual(status["render_profile"], "underwater")
            self.assertEqual(bridge.restart()["render_profile"], "underwater")
            self.assertEqual(spawn.call_count, 2)
            first, second = spawn.call_args_list
            args = first.args[0]
            self.assertIs(first.kwargs["shell"], False)
            self.assertEqual(second.args[0], args)
            self.assertEqual(args.count("--render-pipeline"), 1)
            self.assertEqual(args.count("--disable-ray-tracing"), 1)
            self.assertEqual(args[args.index("--render-pipeline") + 1], "pipeline/underwater.renderpipeline")
            self.assertEqual(args[args.index("--startup-level") + 1], "level/underwater.level")
            self.assertEqual(args[args.index("--vsync") + 1], "off")
            self.assertIsNone(bridge.stop()["render_profile"])


if __name__ == "__main__":
    unittest.main()
