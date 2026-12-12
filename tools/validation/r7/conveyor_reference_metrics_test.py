"""Controls for reference metrics and rejecting unproven moving captures."""

import unittest
import copy

import numpy as np
from PIL import Image, ImageFilter

from conveyor_reference_metrics import SAMPLES, analyze, capture_profile, compare, dilate, quality, record_profile


class ReferenceMetricTest(unittest.TestCase):
    def test_only_unsaturated_history_identifies_first_frame_of_hold(self):
        profiles = {10: {}, 11: {}}
        record_profile(profiles, {"frame_number": 16, "gpu_frame_number": 14, SAMPLES: 4}, ())
        self.assertEqual(profiles[10][SAMPLES], 0)
        self.assertEqual(profiles[10]["stationary_run_end"], 14)
        record_profile(profiles, {"frame_number": 77, "gpu_frame_number": 75, SAMPLES: 64}, ())
        self.assertNotIn(SAMPLES, profiles[11])

    def test_motion_must_come_from_the_captured_graph_frame(self):
        profiles = {}
        camera = dict(frame_number=10, path_trace_camera_x=0., path_trace_camera_y=20.,
                      path_trace_camera_z=5., temporal_aa_effective=True)
        capture = {"render_frame_number": 10}
        record_profile(profiles, {**camera, "gpu_frame_number": 8, SAMPLES: 0}, camera.keys())
        with self.assertRaisesRegex(ValueError, "Missing graph"):
            capture_profile(capture, profiles, [0., 20., 5.], True)
        record_profile(profiles, {"frame_number": 12, "gpu_frame_number": 10, SAMPLES: 2}, camera.keys())
        with self.assertRaisesRegex(ValueError, "stationary history"):
            capture_profile(capture, profiles, [0., 20., 5.], True)
        self.assertNotIn(SAMPLES, profiles[12])

    def test_interrupted_sweep_cannot_publish_accepted_metrics(self):
        with self.assertRaisesRegex(ValueError, "Incomplete reference sweep"):
            analyze({"offsets": [.15], "steps": [.006], "repeats": 2,
                     "samples": [], "references": []})

    def test_blur_reduces_variation_but_fails_reference_detail(self):
        y, x = np.mgrid[:64, :128]
        reference = .5 + .4 * np.sin(x * np.pi / 3)
        blurred = np.asarray(Image.fromarray((reference * 255).astype(np.uint8)).filter(
            ImageFilter.GaussianBlur(2)), dtype=np.float64) / 255
        mask = np.ones(reference.shape, dtype=bool)
        exact = quality(reference, reference, mask)
        soft = quality(blurred, reference, mask)
        self.assertEqual(exact["rms"], 0)
        self.assertAlmostEqual(exact["reference_edge_gain"], 1)
        self.assertGreater(soft["gradient_rms"], .1)
        self.assertLess(soft["reference_edge_gain"], .3)
        # Constant blur has zero inter-frame difference; this alone is not a pass.
        self.assertEqual(float(np.std(np.stack([blurred, blurred]), axis=0).mean()), 0)

    def test_missing_coverage_is_measured_outside_instantaneous_id(self):
        reference = np.zeros((24, 24))
        reference[8:16, 10:12] = 1
        support = dilate(reference > 0)
        result = quality(np.zeros_like(reference), reference, support)
        self.assertGreater(result["rms"], .3)
        self.assertGreater(result["pixels"], int((reference > 0).sum()))
        self.assertEqual(result["reference_edge_gain"], 0)

    def test_pose_and_frame_provenance_are_required(self):
        p = {"frame_number": 10, "path_trace_camera_x": .1,
             "path_trace_camera_y": 21.8, "path_trace_camera_z": 10,
             "temporal_aa_effective": True, SAMPLES: 0}
        capture_profile({"render_frame_number": 10}, {10: p}, [.1, 21.8, 10], True)
        with self.assertRaises(ValueError):
            capture_profile({"render_frame_number": 11}, {10: p}, [.1, 21.8, 10], True)
        with self.assertRaises(ValueError):
            capture_profile({"render_frame_number": 10}, {10: p}, [.2, 21.8, 10], True)
        p[SAMPLES] = 1
        with self.assertRaises(ValueError):
            capture_profile({"render_frame_number": 10}, {10: p}, [.1, 21.8, 10], True)

    def test_reference_improvement_cannot_override_detail_regression(self):
        before = {"schema": "test", "measurements": [
            {"object": "fine", "offset": offset, "step_metres_per_update": .006,
             "repeat": repeat, "taa": True,
             "prelude_render_frames": 21,
             "moving_vs_settled": {"rms": .1, "gradient_rms": .02, "reference_edge_gain": .9}}
            for offset in (-.15, .15) for repeat in range(2)]}
        after = copy.deepcopy(before)
        for row in after["measurements"]:
            row["moving_vs_settled"].update(rms=.05, gradient_rms=.04, reference_edge_gain=.4)
        result = compare(before, after)["objects"]["fine"]
        self.assertTrue(result["reference_error_improved_beyond_repeat_variation"])
        self.assertFalse(result["detail_error_not_increased"])
        self.assertFalse(result["edge_contrast_retained"])
        after["native_extent"] = [123, 456]
        with self.assertRaises(ValueError): compare(before, after)


if __name__ == "__main__": unittest.main()
