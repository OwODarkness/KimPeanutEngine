"""Synthetic controls for the authored single-candle image checks."""

import json
import unittest

import numpy as np

from particle_candle import LEVEL, analyze, placement


class CandleTests(unittest.TestCase):
    def setUp(self):
        self.level = json.loads(LEVEL.read_text(encoding="utf-8"))
        off = np.zeros((362, 640, 3), dtype=np.int16)
        y, x = np.indices(off.shape[:2])
        wx, wy = placement(self.level, 640, 362)["tip_px"]

        def flame(lean):
            frame = off.copy()
            rise = wy - y
            body = (rise > 3) & (rise < 70) & (abs(x - wx - lean * rise) < (71 - rise) / 4)
            frame[body] = [190, 100, 50]
            frame[np.hypot(x - wx, y - wy) <= 5] = [10, 50, 130]
            return frame

        self.frames = dict(off=off, on=flame(0), bend=flame(0.2), repeat=flame(0), hidden=off.copy())

    def test_camera_projection_and_positive_controls(self):
        report = analyze(self.frames, self.level)
        self.assertEqual(report["issues"], {})
        np.testing.assert_allclose(report["wick"]["tip_px"], [317.013, 124.970], atol=0.01)

    def test_depth_offset_is_checked_independently_of_image(self):
        emitter = next(o for o in self.level["objects"] if o["id"] == "wick_flame")
        emitter["transform"]["position"][2] += 0.05
        report = analyze(self.frames, self.level)
        self.assertEqual(set(report["issues"]), {"placement_3d"})

    def test_detached_flame(self):
        for key in ("on", "bend", "repeat"):
            self.frames[key] = np.roll(self.frames[key], -42, axis=0)
        issues = analyze(self.frames, self.level)["issues"]
        self.assertIn("on.attachment", issues)
        self.assertIn("bend.rise", issues)

    def test_no_motion(self):
        self.frames["bend"] = self.frames["on"]
        self.assertIn("motion", analyze(self.frames, self.level)["issues"])

    def test_flat_red_body(self):
        wx, wy = map(round, placement(self.level, 640, 362)["tip_px"])
        self.frames["on"] = self.frames["off"].copy()
        self.frames["on"][wy - 70:wy - 5, wx - 10:wx + 11] = [220, 0, 0]
        issues = analyze(self.frames, self.level)["issues"]
        self.assertIn("on.taper", issues)
        self.assertIn("on.color", issues)

    def test_replay_and_occlusion(self):
        self.frames["repeat"][0, 0] += 1
        self.frames["hidden"] = self.frames["on"]
        report = analyze(self.frames, self.level)
        self.assertEqual(set(report["issues"]), {"replay", "occlusion"})
        self.assertEqual(report["replay"]["changed_pixels"], 1)

    def test_extent_mismatch(self):
        self.frames["hidden"] = self.frames["hidden"][1:]
        with self.assertRaisesRegex(ValueError, "equal-size"):
            analyze(self.frames, self.level)


if __name__ == "__main__":
    unittest.main()
