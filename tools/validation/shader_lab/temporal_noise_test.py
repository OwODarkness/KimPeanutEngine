"""Synthetic controls for Shader Lab temporal capture comparisons."""

import tempfile
import unittest
from pathlib import Path

import numpy as np
from PIL import Image

from temporal_noise import compare, save_heatmap


class TemporalNoiseTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)

    def png(self, name, pixels):
        path = self.root / f"{name}.png"
        Image.fromarray(pixels).save(path)
        return path

    def test_fixed_camera_preserves_control_noise_and_excludes_static_brightness(self):
        start = np.full((2, 4, 3), 30, dtype=np.uint8)
        end = start.copy()
        end[0, 1] += 12
        end[1, 2] += 8
        control_end = start.copy()
        control_end[1, 2] += 8
        capture = [self.png("on0", start + 40), self.png("on1", end + 40)]
        control = [self.png("off0", start), self.png("off1", control_end)]

        report, maps = compare(capture, control, region=(1, 0, 3, 2))
        self.assertEqual(report["mode"], "fixed_camera")
        self.assertEqual(report["sequences"]["capture"]["temporal_change"]["peak_xy"], [1, 0])
        np.testing.assert_array_equal(maps["capture"]["temporal_change"], [[12, 0, 0], [0, 8, 0]])
        np.testing.assert_array_equal(maps["control"]["temporal_change"], [[0, 0, 0], [0, 8, 0]])

        output = self.root / "heatmap.png"
        save_heatmap(output, maps, 24)
        with Image.open(output) as heatmap:
            self.assertEqual(heatmap.getpixel((1, 25)), heatmap.getpixel((261, 25)))
        with self.assertRaises(FileExistsError):
            save_heatmap(output, maps, 24)

    def test_same_pose_references_cancel_camera_motion(self):
        pose1 = np.zeros((1, 4, 3), dtype=np.uint8)
        pose1[0, 0] = 80
        pose2 = np.roll(pose1, 1, axis=1)
        moving2 = pose2.copy()
        moving2[0, 3] = 18
        frames = [self.png("move0", pose1), self.png("move1", moving2)]
        references = [self.png("pose0", pose1), self.png("pose1", pose2)]

        report, maps = compare(frames, references=references)
        self.assertEqual(report["mode"], "settled_reference_per_pose")
        np.testing.assert_array_equal(maps["capture"]["temporal_change"], [[0, 0, 0, 18]])
        self.assertAlmostEqual(maps["capture"]["reference_error"][0, 3], 18 / np.sqrt(2))

    def test_rejects_invalid_sequences_and_regions(self):
        first = self.png("a", np.zeros((1, 2, 3), dtype=np.uint8))
        second = self.png("b", np.zeros((1, 2, 3), dtype=np.uint8))
        resized = self.png("c", np.zeros((2, 2, 3), dtype=np.uint8))
        with self.assertRaisesRegex(ValueError, "distinct"):
            compare([first, first])
        with self.assertRaisesRegex(ValueError, "Expected an RGB"):
            compare([first, resized])
        with self.assertRaisesRegex(ValueError, "same length"):
            compare([first, second], [first])
        with self.assertRaisesRegex(ValueError, "both sequences"):
            compare([first, second], [first, second], [first, second])
        with self.assertRaisesRegex(ValueError, "one settled reference"):
            compare([first, second], references=[first])
        with self.assertRaisesRegex(ValueError, "inside the capture"):
            compare([first, second], region=(1, 0, 2, 1))


if __name__ == "__main__":
    unittest.main()
