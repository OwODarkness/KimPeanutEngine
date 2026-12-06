#!/usr/bin/env python3
"""Matched Cornell comparison; PT is enabled only by explicit --mode pt.

Launch the matching visible runtime through MCP, then disconnect MCP before
sampling. This script restores PT disabled before closing its command client.
"""

import argparse
import json
import math
import time
from pathlib import Path

from validate_gi5 import Session, ROOT, PREFIX, percentile, write


class Comparison(Session):
    spp = 0

    def stats(self):
        import ctypes
        if ctypes.windll.user32.IsIconic(self.window):
            raise RuntimeError("Minimized; reject comparison window")
        value = self.command("stats", {"json": True})
        if value["viewport_width"] != 1920 or value["viewport_height"] != 1080:
            raise RuntimeError("Comparison viewport changed")
        if value["last_required_graph_failure.valid"] or value["temporal_aa_effective"]:
            raise RuntimeError("Graph failure or unexpected TAA")
        if value["path_tracing_enabled"] != bool(self.spp) or value["path_trace_active"] != bool(self.spp):
            raise RuntimeError("Wrong comparison integrator")
        if value["ray_query_shadows_active"] == bool(self.spp):
            raise RuntimeError("Wrong shadow mode")
        if self.spp:
            if value["path_trace_samples_per_dispatch"] != self.spp or value["path_trace_max_continuation_bounces"] != 8:
                raise RuntimeError("Wrong PT sample/bounce budget")
        elif value.get(PREFIX + "world_trace.metric.world_active") != 1 or value.get(PREFIX + "world_trace.metric.world_initialized") != 12288:
            raise RuntimeError("GI5 field not ready")
        return value

    def configure(self, spp):
        self.spp = spp
        settings = json.loads((ROOT / "tools/validation/r6/sponza_motion_fixture.json").read_text())["path_tracing"]
        settings.update(enabled=bool(spp), hybrid_ray_query_shadows=not bool(spp), samples_per_dispatch=spp or 4)
        self.command("render.path_tracing.configure", settings)
        self.command("render.temporal_aa.configure", {"enabled": False, "history_weight": .9})
        from validate_gi5 import POSES
        self.set_pose(*POSES["cornell"])
        self.wait(120)

    def windows(self, label):
        for repeat in range(1, 4):
            self.wait(120)
            before = self.camera()
            records, previous, stable = [], -1, None
            started = time.monotonic()
            while len(records) < 120:
                if time.monotonic() - started > 120:
                    raise TimeoutError("Incomplete Cornell window")
                value = self.stats()
                frame = value["gpu_frame_number"]
                if frame <= previous or value["graph.gpu_coverage"] != "complete":
                    continue
                if not value["textures_tracked_residency_complete"]:
                    raise RuntimeError("Cold texture residency")
                state = (value["graph.definition_hash"], value["textures_resident_bytes"], value.get(PREFIX + "world_trace.metric.world_reset_count"))
                stable = stable or state
                if stable != state:
                    raise RuntimeError("Graph, lighting epoch or residency changed")
                if not self.spp and value.get(PREFIX + "temporal.metric.history_valid") != 1:
                    raise RuntimeError("Cold GI history")
                previous = frame
                records.append(value)
            after = self.camera()
            keys = ("total_gpu_ms", "frame_total_ms", "cpu_record_ms", "cpu_total_ms", "frame_pacing_ms")
            metrics = {key: {"p50": percentile([r[key] for r in records], .5), "p95": percentile([r[key] for r in records], .95)} for key in keys}
            report = {"mode": label, "spp": self.spp, "continuation_bounces": 8 if self.spp else None,
                      "configuration": "RelWithDebInfo", "api": "vulkan", "viewport": [1920, 1080], "taa": False,
                      "fixture": "level/gi2_cornell.level", "camera_before": before, "camera_after": after,
                      "count": len(records), "warmup_gpu_frames": 120, "metrics": metrics, "samples": records}
            write(ROOT / "build" / f"cornell-pt-gi5-{label}-{repeat}.json", report)
            print(json.dumps({"mode": label, "repeat": repeat, "metrics": metrics}), flush=True)

    def reference(self, target, label):
        deadline = time.monotonic() + 120
        while True:
            value = self.stats()
            if value["path_trace_samples"] >= target:
                break
            if time.monotonic() > deadline:
                raise TimeoutError("PT reference did not converge to requested sample count")
            time.sleep(.05)
        before = self.stats()
        self.camera()
        path = f"save/screenshots/validation/cornell-pt-gi5-{label}.png"
        result = self.command("render.screenshot", {"path": path, "view": "scene_color"})
        if not result.get("success"):
            raise RuntimeError(str(result))
        self.camera()
        after = self.stats()
        write(ROOT / "build" / f"cornell-pt-gi5-{label}-capture.json", {"path": path, "before": before, "after": after})
        print(json.dumps({"capture": label, "samples_before": before["path_trace_samples"], "samples_after": after["path_trace_samples"]}), flush=True)

    def run(self):
        self.fit_extent()
        if self.args.mode == "pt":
            self.configure(1)
            self.windows("pt1")
            self.configure(4)
            self.reference(4096, "pt-reference-4096")
            self.reference(8192, "pt-reference-8192")
            self.windows("pt4")
        else:
            self.configure(0)
            self.windows("gi5")
            for index in range(4):
                self.wait(4)
                self.camera()
                path = f"save/screenshots/validation/cornell-pt-gi5-gi5-{index}.png"
                result = self.command("render.screenshot", {"path": path, "view": "scene_color"})
                if not result.get("success"):
                    raise RuntimeError(str(result))
                self.camera()
            write(ROOT / "build/cornell-pt-gi5-gi5-capture.json", self.stats())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pid", required=True, type=int)
    parser.add_argument("--mode", choices=("pt", "gi5"), required=True)
    args = parser.parse_args()
    args.port, args.fixture, args.operation = 37489, "cornell", "compare"
    args.width, args.height, args.capture_size = 1920, 1080, 0
    session = Comparison(args)
    try:
        session.run()
    finally:
        try:
            settings = json.loads((ROOT / "tools/validation/r6/sponza_motion_fixture.json").read_text())["path_tracing"]
            settings.update(enabled=False, hybrid_ray_query_shadows=True)
            session.command("render.path_tracing.configure", settings)
        finally:
            session.client.close()


if __name__ == "__main__":
    main()
