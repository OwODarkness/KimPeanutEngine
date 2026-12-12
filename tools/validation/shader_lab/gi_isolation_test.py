"""Synthetic controls for the offline GI evidence comparator."""

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np

from gi_isolation import compare, measure


def fixture(root, scene, size, scale):
    folder = root / scene
    folder.mkdir()
    frames = {}
    for index, (state, value) in enumerate((("lit", 2), ("closed", 0.25), ("open", 1.5), ("reclosed", 0.25))):
        plane = np.full((size, size), 16, dtype=np.float16)
        plane[1:3, 1:3] = value * scale
        frame = {"frame": index, "settled": True, "irradiance": state + ".npy"}
        np.save(folder / frame["irradiance"], plane)
        if state in ("closed", "reclosed"):
            frame["source"] = state + "-source.npy"
            np.save(folder / frame["source"], np.zeros_like(plane))
        frames[state] = frame
    manifest = {"scene": scene, "revision": "test", "gi_mode": "world", "shadow_mode": "ray_query",
                "space": "linear", "path_trace": False, "receiver_roi": [1, 1, 2, 2],
                "lit_roi": [1, 1, 2, 2], "frames": frames,
                "limits": {"max_leak_ratio": 0.05, "min_open_gain": 0.1, "max_direct": 0.001}}
    path = folder / "manifest.json"
    path.write_text(json.dumps(manifest), encoding="utf8")
    return path


def use_reports(path):
    manifest = json.loads(path.read_text())
    for state, frame in manifest["frames"].items():
        roi = manifest["lit_roi" if state == "lit" else "receiver_roi"]
        report = {"schema": "render.lab.v1", "operation": "measure_gi", "state": "completed",
                  "terminal": True, "capture_frame": frame["frame"], "selection": path.parent.name,
                  "metric_origin": "top_left", "space": "linear",
                  "roi": roi, "irradiance": measure(path.parent / frame.pop("irradiance"), roi),
                  "source": measure(path.parent / frame.pop("source", "closed-source.npy"), roi)}
        report["extent"] = report["irradiance"]["extent"]
        frame["report"] = state + ".json"
        (path.parent / frame["report"]).write_text(json.dumps(report))
    path.write_text(json.dumps(manifest))


class GiIsolationTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.original = fixture(Path(tmp.name), "original", 6, 1)
        self.reduced = fixture(Path(tmp.name), "reduced", 4, 2)

    def cli(self, expected_code, *flags):
        command = [sys.executable, "-B", *flags, Path(__file__).with_name("gi_isolation.py"),
                   self.original, self.reduced]
        result = subprocess.run(command, capture_output=True, text=True)
        self.assertEqual(result.returncode, expected_code, result.stderr + result.stdout)
        return json.loads(result.stdout)

    def test_native_reports_and_arrays_produce_identical_metrics(self):
        baseline = compare(self.original, self.reduced)
        use_reports(self.original)
        self.assertEqual(compare(self.original, self.reduced)["verdict"], "reproduced")
        use_reports(self.reduced)
        result = self.cli(0, "-S")
        for scene in ("original", "reduced"):
            self.assertEqual(result[scene]["selection"], scene)
            for key in ("lit", "receiver", "direct", "open_gain", "leak"):
                self.assertEqual(result[scene][key], baseline[scene][key])

    def test_invalid_reports_cannot_reproduce_a_failure(self):
        use_reports(self.reduced)
        path = self.reduced.parent / "closed.json"
        report = json.loads(path.read_text())
        for change in ({"terminal": False}, {"state": "failed"}, {"schema": "other"},
                       {"operation": "freeze"}, {"selection": "stale"}, {"capture_frame": 3},
                       {"metric_origin": "bottom_left"}, {"space": "srgb"}, {"extent": [64, 64]},
                       {"roi": [0, 1, 2, 2]}, {"source": {}},
                       {"source": {**report["source"], "pixels": 3}},
                       {"source": {**report["source"], "max": 0.0001}},
                       {"irradiance": {**report["irradiance"], "mean": float("nan")}},
                       {"irradiance": {**report["irradiance"], "worst_xy": [3, 1]}},
                       {"irradiance": {**report["irradiance"], "extent": [4, 5]}}):
            with self.subTest(change=change):
                path.write_text(json.dumps({**report, **change}))
                self.assertEqual(compare(self.original, self.reduced)["verdict"], "inconclusive")
        report["source"].update(mean=0.1, p95=0.1, max=0.1)
        path.write_text(json.dumps(report))
        self.assertIn("reduced.direct_source_not_dark", compare(self.original, self.reduced)["reasons"])

    def test_verdict_tracks_independent_limits(self):
        result = self.cli(0)
        self.assertEqual(result["verdict"], "reproduced")
        for scene in ("original", "reduced"):
            self.assertEqual(result[scene]["receiver"]["closed"]["leak_ratio"], 0.125)
            self.assertEqual(result[scene]["open_gain"], 0.625)
        for path, verdict, code in ((self.reduced, "not_reproduced", 1), (self.original, "inconclusive", 2)):
            manifest = json.loads(path.read_text())
            manifest["limits"]["max_leak_ratio"] = 0.125
            path.write_text(json.dumps(manifest))
            self.assertEqual(self.cli(code)["verdict"], verdict)

    def test_failed_controls_are_inconclusive(self):
        for state, value, reason in (("closed-source", 0.1, "direct_source_not_dark"),
                                     ("open", 0, "weak_or_reversed_open_response"),
                                     ("reclosed", 0, "inconsistent_reclosure"),
                                     ("lit", 0, "too dark"), ("closed", np.nan, "Nonfinite")):
            with self.subTest(state=state):
                path = self.reduced.parent / (state + ".npy")
                original = np.load(path)
                np.save(path, np.full_like(original, value))
                result = compare(self.original, self.reduced)
                np.save(path, original)
                self.assertEqual(result["verdict"], "inconclusive")
                self.assertIn(reason, " ".join(result["reasons"]))

    def test_mismatched_or_invalid_captures(self):
        for patch in ({"gi_mode": "ssgi"}, {"revision": "other"}, {"path_trace": True},
                      {"receiver_roi": [1, 1, 4, 4]}, {"frames": {}}, {"space": "srgb"}):
            with self.subTest(patch=patch):
                data = json.loads(self.reduced.read_text())
                self.reduced.write_text(json.dumps({**data, **patch}))
                result = compare(self.original, self.reduced)
                self.reduced.write_text(json.dumps(data))
                self.assertEqual(result["verdict"], "inconclusive")

    def test_local_luminance_and_worst_pixel_ignore_alpha(self):
        path = self.original.parent / "hdr.npy"
        rgba = np.zeros((4, 4, 4), dtype=np.float32)
        rgba[..., 3] = 100
        rgba[2, 1, 0] = 4
        np.save(path, rgba)
        sample = measure(path, [1, 1, 2, 2])
        self.assertAlmostEqual(sample["mean"], 0.2126)
        self.assertAlmostEqual(sample["p95"], 4 * 0.2126 * 0.85)
        self.assertEqual(sample["worst_xy"], [1, 2])


if __name__ == "__main__":
    unittest.main()
