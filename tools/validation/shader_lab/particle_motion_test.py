"""Known cadence controls for the submitted candle trail."""

import math
import unittest

from particle_motion import measure


def trace(hz=0.6, width=0.03, brightness=0.05, lean=0.08):
    frames = []
    for i in range(121):
        wave = math.sin(2 * math.pi * hz * i / 30)
        frames.append({"seconds": i / 30, "tick": i * 4, "sequence": 1, "tip": [lean * wave, 1, 0],
                       "size": 0.4 * (1 + width * wave), "brightness": 1 + brightness * wave})
    return frames


class MotionTests(unittest.TestCase):
    def test_gentle_motion(self):
        result = measure(trace())
        self.assertEqual(result["verdict"], "checks_met")
        self.assertEqual(result["clock_ratio"], 1)
        self.assertAlmostEqual(result["tip_heights_per_second_p95"], 0.3, delta=0.02)
        self.assertAlmostEqual(result["lateral_reversals_per_second"], 1, delta=0.25)

    def test_separate_tip_and_flicker(self):
        self.assertEqual(measure(trace(hz=3, brightness=0, width=0))["issues"], ["fast_tip"])
        self.assertEqual(measure(trace(hz=3, lean=0, brightness=0.1))["issues"], ["rapid_flicker"])
        self.assertEqual(measure(trace(hz=3, lean=0, brightness=0, width=0.1))["issues"], ["rapid_flicker"])
        self.assertEqual(measure(trace(hz=0))["issues"], ["still_flame"])

    def test_distinguishes_clock_from_animation(self):
        frames = trace()
        for row in frames:
            row["seconds"] *= 1.5
        self.assertEqual(measure(frames)["issues"], ["clock_drift"])
        for row in frames:
            row["tick"] = 120
        self.assertEqual(measure(frames)["issues"], ["clock_stopped"])

    def test_restarts_and_missing_data_have_no_verdict(self):
        for bad in ({"sequence": 2}, {"tick": 0}, {"brightness": None}, {"size": float("inf")}):
            frames = trace()
            frames[50].update(bad)
            self.assertEqual(measure(frames)["verdict"], "inconclusive")
        self.assertEqual(measure(trace()[::6])["verdict"], "inconclusive")


if __name__ == "__main__":
    unittest.main()
