"""Packed data/coverage semantics; run with python -m unittest discover."""

import unittest
import numpy as np

from conveyor_alias_metrics import decode, project


class CameraProjectionTest(unittest.TestCase):
    def test_zoom_changes_deck_projection(self):
        fixture = dict(camera_position=[0, 0, 0], camera_rotation=[0, -90, 0])
        point = [[0, 1, -4]]
        normal = project(point, fixture, 800, 600)
        zoom = project(point, dict(fixture, field_of_view_degrees=30), 800, 600)
        self.assertAlmostEqual((300 - zoom[0, 1]) / (300 - normal[0, 1]),
                               np.tan(np.radians(29)) / np.tan(np.radians(15)))


class PackedTemporalDifferenceTest(unittest.TestCase):
    def test_signed_error_ids_and_status_are_independent(self):
        # Error codes 0, 32768 and 65535; IDs 1, 300 and 16383.
        rgba = np.array([[[0, 0, 1, 64], [0, 128, 44, 129], [255, 255, 255, 127]]], dtype=np.uint8)
        identity, status, delta, edge = decode(rgba)
        np.testing.assert_array_equal(identity, [[1, 300, 16383]])
        np.testing.assert_array_equal(status, [[1, 2, 1]])
        np.testing.assert_allclose(delta, [[-1, 1 / 65535, 1]])
        self.assertTrue(edge.all())
        retained = status == 1
        self.assertEqual(int(retained.sum()), 2)
        self.assertEqual(int((status == 2).sum()), 1)
        self.assertEqual(float(np.sqrt(np.mean(delta[retained]**2))), 1.0)

    def test_invalid_format_cannot_be_silently_measured(self):
        with self.assertRaises(ValueError):
            decode(np.zeros((2, 2, 3), dtype=np.uint8))

    def test_srgb_attachment_round_trip_retains_all_data_bytes(self):
        # The diagnostic writes linear values into an sRGB capture attachment.
        encoded = np.arange(256, dtype=np.float64) / 255
        linear = np.where(encoded <= .04045, encoded / 12.92, ((encoded + .055) / 1.055)**2.4)
        stored = np.where(linear <= .0031308, linear * 12.92, 1.055 * linear**(1 / 2.4) - .055)
        np.testing.assert_array_equal(np.rint(stored * 255).astype(int), np.arange(256))


if __name__ == "__main__":
    unittest.main()
