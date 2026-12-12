"""Synthetic controls for the offline dungeon benchmark comparison."""

import json
import tempfile
import unittest
from pathlib import Path

from particle_compare import LEVELS, METRICS, PROFILE, compare


def fixture(arm, tag, timing):
    count = 30000 if arm == "particles" else 0
    features = {key: {"active": False} for key in ("path_tracing", "ray_query_shadows", "rtgi")}
    features.update(taa={"active": True}, many_lights={"active": True},
                    clustered_lighting={"active": True, "admitted_lights": 1001, "light_admission_omitted": 0},
                    particles={"active": True, "particle_live": count})
    start = dict(api="vulkan", mode="deferred", root=f"pipeline/{PROFILE}.renderpipeline", frame_valid=True,
                 submission_serial=6, frame=5, viewport_width=1280, viewport_height=720, features=features,
                 executed_types=["render.particles", "render.temporal_aa"])
    rows = [dict(dict.fromkeys(METRICS, timing + i), instances=count, bytes=32 * count, draws=int(bool(count)),
                 gpu_status="available", frame=128+i, graph_frame=125+i, serial=126+i) for i in range(3)]
    summary = {k: dict(samples=3, p50=rows[1][k], p95=rows[2][k]) for k in METRICS}
    return dict(complete=True, level=LEVELS[arm], profile=PROFILE, configuration="RelWithDebInfo", api="vulkan",
                commit="rev", tree=[], log=tag, binary_sha256="a"*64, residency_bytes=100, verified_at_ready=True,
                recipe={"pipeline": start["root"]}, camera=dict(id="crypt_view", field_of_view_degrees=59,
                    transform=dict(position=[0, 1, 2], rotation_degrees=[0, -90, 0])),
                live=dict(start=start, warmup_frames=120, rows=rows, summary=summary))


class ComparisonTests(unittest.TestCase):
    def setUp(self):
        root = tempfile.TemporaryDirectory()
        self.addCleanup(root.cleanup)
        self.root = Path(root.name)

    def write(self, data):
        path = self.root / data["log"]
        path.write_text(json.dumps(data), encoding="utf-8")
        return path

    def test_median_and_spread_are_across_runs(self):
        mesh = [self.write(fixture("mesh", f"m{i}", i)) for i in (1, 4, 5)]
        fire = [self.write(fixture("particles", f"p{i}", i)) for i in (3, 6, 8)]
        result = compare(mesh, fire)
        timing = result["metrics"]["graph_gpu_ms"]
        self.assertEqual(timing["p50"]["mesh"], {"median": 5, "range": [2, 6]})
        self.assertEqual(timing["p95"]["particles_minus_mesh"], 2)
        self.assertEqual(result["runs"]["particles"][0]["windows"]["serial"], [126, 128])

    def test_rejects_invalid_or_unmatched_samples(self):
        mesh = self.write(fixture("mesh", "mesh", 1))
        for mutate in (lambda r: r.update(commit="different"),
                       lambda r: r.update(binary_sha256="b"*64),
                       lambda r: r.update(tree=[" M asset/shader/particles.frag"]),
                       lambda r: r["live"]["start"].update(viewport_width=800),
                       lambda r: r["camera"].update(field_of_view_degrees=70),
                       lambda r: r["live"]["start"]["features"]["path_tracing"].update(active=True),
                       lambda r: r["live"]["rows"][1].update(serial=126),
                       lambda r: r["live"]["rows"][0].update(gpu_ms=None),
                       lambda r: r["live"]["rows"].pop()):
            fire = fixture("particles", "fire", 2)
            mutate(fire)
            with self.assertRaises(ValueError):
                compare([mesh], [self.write(fire)])


if __name__ == "__main__":
    unittest.main()
