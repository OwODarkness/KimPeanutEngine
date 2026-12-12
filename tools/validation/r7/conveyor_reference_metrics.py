"""Pose-matched moving/settled/spatial-reference controls for the conveyor fixture.

MCP owns launch and readiness. This bounded replay uses the existing JSON-lines
transport because native tools do not expose timed or batched camera replay.
"""

from __future__ import annotations

import argparse
import copy
import hashlib
import json
import math
from pathlib import Path
import re
import socket
import subprocess
import time

import numpy as np
from PIL import Image, ImageFilter

import conveyor_alias_metrics as alias

ROOT = alias.ROOT
SAMPLES = "pass.raster/taa/temporal_aa_resolve.metric.stationary_samples"


def luminance(path, size=None):
    rgb = np.asarray(Image.open(path).convert("RGB"), dtype=np.float64) / 255
    linear = np.where(rgb <= .04045, rgb / 12.92, ((rgb + .055) / 1.055)**2.4)
    if size:
        linear = np.stack([np.asarray(Image.fromarray(linear[:, :, c].astype(np.float32)).resize(
            size, Image.Resampling.LANCZOS)) for c in range(3)], axis=2)
    return linear @ np.array([.2126, .7152, .0722])


def dilate(mask, radius=2):
    return np.asarray(Image.fromarray(mask.astype(np.uint8) * 255).filter(
        ImageFilter.MaxFilter(radius * 2 + 1))) > 0


def quality(candidate, reference, mask):
    if candidate.shape != reference.shape or mask.shape != reference.shape or not mask.any():
        raise ValueError("Matched nonempty native-resolution support is required")
    error = candidate - reference
    cg, rg = np.stack(np.gradient(candidate)), np.stack(np.gradient(reference))
    signal = float(np.sum(rg[:, mask]**2))
    return {"rms": float(np.sqrt(np.mean(error[mask]**2))),
            "mae": float(np.abs(error[mask]).mean()),
            "abs_p95": float(np.quantile(np.abs(error[mask]), .95)),
            "gradient_rms": float(np.sqrt(np.mean((cg[:, mask] - rg[:, mask])**2))),
            "reference_edge_gain": float(np.sum(cg[:, mask] * rg[:, mask]) / signal) if signal > 1e-12 else None,
            "pixels": int(mask.sum())}


def blur_control(reference):
    kernel = np.exp(-np.arange(-4, 5, dtype=np.float64)**2 / 8)
    kernel /= kernel.sum()
    value = reference
    for axis in (0, 1):
        padding = [(0, 0)] * 2
        padding[axis] = (4, 4)
        value = np.apply_along_axis(lambda row: np.convolve(row, kernel, mode="valid"),
                                    axis, np.pad(value, padding, mode="reflect"))
    return value


def record_profile(profiles, stats, fields):
    # Graph metrics arrive with the completed GPU frame, after its camera pose.
    frame = stats["frame_number"]
    profiles.setdefault(frame, {}).update({key: stats.get(key) for key in fields})
    completed = stats.get("gpu_frame_number")
    if completed in profiles and SAMPLES in stats:
        profiles[completed][SAMPLES] = stats[SAMPLES]
    # Each submitted stationary frame increments this counter by one.
    # An unsaturated run proves its first frame even if telemetry skipped it.
    count = stats.get(SAMPLES)
    if completed is not None and count is not None and 0 < count < 64:
        first = completed - int(count)
        if first in profiles and SAMPLES not in profiles[first]:
            profiles[first][SAMPLES] = 0
            profiles[first]["stationary_run_end"] = completed
    if len(profiles) > 256:
        profiles.pop(next(iter(profiles)))


def capture_profile(capture, profiles, position, taa):
    frame = capture["render_frame_number"]
    if frame not in profiles:
        raise ValueError(f"No exact stats snapshot for captured render frame {frame}")
    profile = profiles[frame]
    actual = [profile[f"path_trace_camera_{axis}"] for axis in "xyz"]
    if not np.allclose(actual, position, rtol=0, atol=2e-6):
        raise ValueError("Captured camera pose does not match the intended sample")
    if taa and profile.get(SAMPLES) is None:
        raise ValueError("Missing graph metric for captured render frame")
    if taa and profile[SAMPLES] != 0:
        raise ValueError("Moving capture already accumulated stationary history")
    if profile["temporal_aa_effective"] != taa:
        raise ValueError("Captured TAA mode changed")
    return {key: profile.get(key) for key in ("frame_number", "path_trace_camera_x",
        "path_trace_camera_y", "path_trace_camera_z", "viewport_width", "viewport_height",
        "temporal_aa_effective", "temporal_aa_history_valid", "temporal_aa_reset_count",
        "temporal_aa_reset_reason", "temporal_aa_jitter_uv_x", "temporal_aa_jitter_uv_y", SAMPLES,
        "stationary_run_end")}


class Collector:
    def __init__(self, args):
        self.args = args
        windows = alias.module("reference_windows", "tools/validation/cluster_geometry/cg0_runtime.py")
        time.sleep(1.5)
        self.user, self.handle = windows.window(args.pid, background=getattr(args, "background", False))
        if self.user.IsIconic(self.handle) or not self.user.IsWindowVisible(self.handle):
            raise RuntimeError("Expected visible GLFW30 on Default")
        replay = alias.module("reference_replay", "tools/validation/r6/runtime_replay.py")
        self.resize_helpers = alias.module("reference_resize", "tools/validation/r7/taa_validation.py")
        self.client = replay.RuntimeClient("127.0.0.1", 37373, buffering=65536, poll_seconds=.001)
        self.client.socket.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.fixture = json.loads((alias.HERE / "conveyor_fixture.json").read_text())
        rows = replay.flatten_actor_page(self.command("actor.list", {
            "name_contains": self.fixture["camera_actor"], "offset": 0, "limit": 2}))
        if len(rows) != 1: raise RuntimeError("Expected conveyor fixture camera")
        self.camera = rows[0]
        self.profiles = {}
        self.original_size = self.resize_helpers.window_client_size(args.pid)
        self.report = {"schema": "kimpeanut.conveyor.reference.v1", "fixture": self.fixture,
            "revision": subprocess.check_output(["git", "rev-parse", "HEAD"], text=True, cwd=ROOT).strip(),
            "working_tree": subprocess.check_output(["git", "status", "--short"], text=True, cwd=ROOT),
            "configuration": args.configuration, "graphics_api": "vulkan", "desktop": "Default",
            "foreground_at_start": self.user.GetForegroundWindow() == self.handle,
            "source_sha256": {str(path.relative_to(ROOT)): hashlib.sha256(path.read_bytes()).hexdigest()
                for path in [ROOT / "asset/shader/temporal_aa.frag", ROOT / "asset/level/taa_conveyor.level",
                             *sorted((ROOT / "asset/pipeline").rglob("*.renderpipeline"))]},
            "native_extent": [960, 540], "reference_extent": [1920, 1080],
            "offsets": args.offsets, "steps": args.steps, "repeats": args.repeats,
            "samples": [], "references": [], "rejected_attempts": [], "complete": False,
            "method": "Exact captured-render-frame pose and moving-state checks; settled and 2x TAA-off references; no image alignment or exposure fitting"}

    def command(self, name, arguments=None):
        return self.client.command(name, arguments or {})["data"]

    def stats(self):
        if self.user.IsIconic(self.handle) or not self.user.IsWindowVisible(self.handle):
            raise RuntimeError("Engine hidden or minimized")
        return self.accept_stats(self.command("stats", {"json": True}))

    def accept_stats(self, p):
        if p["path_trace_active"] or p["last_required_graph_failure.valid"] or not p["textures_tracked_residency_complete"]:
            raise RuntimeError("Invalid runtime mode, graph failure or incomplete residency")
        if p.get("pass.raster/lighting/compose.metric.gi_effective_mode") != 3:
            raise RuntimeError("Expected current GI5 effective mode 3")
        fields = ["frame_number", "temporal_aa_effective", "viewport_width", "viewport_height",
                  "temporal_aa_jitter_uv_x", "temporal_aa_jitter_uv_y",
                  "temporal_aa_history_valid", "temporal_aa_reset_count", "temporal_aa_reset_reason",
                  *[f"path_trace_camera_{axis}" for axis in "xyz"]]
        record_profile(self.profiles, p, fields)
        return p

    def position(self, offset):
        p = list(self.fixture["camera_position"])
        p[0] += offset
        return p

    def pose_arguments(self, offset):
        values = {"id": self.camera["id"], "generation": self.camera["generation"]}
        values.update({f"local_position_{axis}": float(v) + 1e-8 for axis, v in zip("xyz", self.position(offset))})
        values.update({f"local_{axis}": float(v) + 1e-8 for axis, v in zip(("pitch", "yaw", "roll"), self.fixture["camera_rotation"])})
        return values

    def pose(self, offset):
        return self.command("actor.transform.set", self.pose_arguments(offset))

    def pose_and_render(self, offset):
        first = self.stats()["frame_number"]
        self.pose(offset)
        deadline = time.monotonic() + 10
        while True:
            p = self.stats()
            actual = [p[f"path_trace_camera_{axis}"] for axis in "xyz"]
            if p["frame_number"] > first and np.allclose(actual, self.position(offset), rtol=0, atol=2e-6): return
            if time.monotonic() > deadline: raise TimeoutError("Camera waypoint was not rendered")

    def taa(self, enabled):
        self.command("render.temporal_aa.configure", {"enabled": enabled, "history_weight": .9})

    def wait(self, frames=8, settled=False):
        first = self.stats()["frame_number"]
        deadline = time.monotonic() + 20
        while True:
            p = self.stats()
            if p["frame_number"] >= first + frames and (not settled or p.get(SAMPLES) == 64): return p
            if time.monotonic() > deadline: raise TimeoutError("Render did not advance/converge")
            time.sleep(.005)

    def resize(self, width, height):
        for _ in range(8):
            p = self.stats()
            if [p["viewport_width"], p["viewport_height"]] == [width, height]: return
            cw, ch = self.resize_helpers.window_client_size(self.args.pid)
            cw += width - p["viewport_width"]; ch += height - p["viewport_height"]
            self.command("window.resize", {"width": cw, "height": ch})
            self.wait(5)
            if self.resize_helpers.window_client_size(self.args.pid) != (cw, ch):
                self.resize_helpers.resize_reference_window(self.args.pid, cw, ch)
                self.wait(5)
        raise RuntimeError("Could not establish matched viewport extent")

    def path(self, label):
        return f"save/screenshots/validation/conveyor-reference-{self.args.tag}-{label}.png"

    def capture(self, label, view="scene_color"):
        before = self.stats()
        result = self.command("render.screenshot", {"view": view, "path": self.path(label)})
        after = self.stats()
        fields = [f"path_trace_camera_{axis}" for axis in "xyz"] + [
            "viewport_width", "viewport_height", "temporal_aa_effective"]
        if any(before[k] != after[k] for k in fields):
            raise RuntimeError("Reference camera, mode or viewport changed during capture")
        result["fixed_state"] = {k: before[k] for k in fields}
        if before["temporal_aa_effective"] and (before.get(SAMPLES) != 64 or after.get(SAMPLES) != 64):
            raise RuntimeError("Reference TAA was not settled")
        return result

    def moving_capture(self, offset, step, taa, label, *, prelude=20, attempts=6):
        for attempt in range(attempts):
            self.pose(offset - step * prelude)
            warm = self.wait(64, settled=taa)
            for i in range(1, prelude): self.pose_and_render(offset - step * (prelude - i))
            # The transport serves one line per game-thread response. Delay the
            # first request by one render, then apply the camera on that render.
            requests = [{"op": "execute", "command": "render.screenshot", "arguments": {
                            "view": "scene_color", "delay_frames": int(attempt % 4 != 3),
                            "path": self.path(f"{label}-try{attempt}")}},
                        {"op": "execute", "command": "actor.transform.set", "arguments": self.pose_arguments(offset)}]
            # Game and render ticks can change phase. Also try submitting the
            # final pose first; the exact-frame checks below still apply.
            pose_first = attempt % 4 == 2
            if pose_first:
                requests[0]["arguments"]["delay_frames"] = 0
                requests.reverse()
            # Queue snapshots before polling. A full stats round trip can skip
            # the frame that publishes the captured graph's GPU measurements.
            requests.extend({"op": "execute", "command": "stats", "arguments": {"json": True}}
                            for _ in range(7))
            self.client.file.write("".join(json.dumps(r) + "\n" for r in requests).encode())
            self.client.file.flush()
            replies = [json.loads(self.client.file.readline()) for _ in requests]
            pending = replies[int(pose_first)]
            deadline = time.monotonic() + 15
            # Keep profiles while readback completes; completion time is not pose.
            for reply in replies[2:]:
                while reply["status"] == "pending":
                    if time.monotonic() > deadline:
                        raise TimeoutError("Moving stats did not complete")
                    reply = self.client.request({"op": "poll", "request_id": reply["request_id"]})
                if reply["status"] != "success":
                    raise RuntimeError(str(reply))
                self.accept_stats(reply["data"])
            while pending["status"] == "pending":
                self.stats()
                pending = self.client.request({"op": "poll", "request_id": pending["request_id"]})
                if time.monotonic() > deadline: raise TimeoutError("Moving readback did not complete")
            if pending["status"] != "success": raise RuntimeError(str(pending))
            capture = pending["data"]
            for _ in range(6):
                frame = capture["render_frame_number"]
                if not taa or frame not in self.profiles or SAMPLES in self.profiles[frame]:
                    break
                if self.stats().get("gpu_frame_number", -1) >= frame:
                    break
            try:
                profile = capture_profile(capture, self.profiles, self.position(offset), taa)
                if taa and (not profile["temporal_aa_history_valid"] or
                            profile["temporal_aa_reset_count"] != warm["temporal_aa_reset_count"]):
                    raise ValueError("Moving sequence reset TAA history")
            except ValueError as error:
                self.report["rejected_attempts"].append({"label": label, "attempt": attempt, "reason": str(error),
                    "profile": self.profiles.get(capture["render_frame_number"]), "capture": capture})
                continue
            return {"offset": offset, "step_metres_per_update": step, "taa": taa,
                    "capture": capture, "profile": profile,
                    "prelude_render_frames": profile["frame_number"] - warm["frame_number"],
                    "foreground_at_completion": self.user.GetForegroundWindow() == self.handle}
        raise RuntimeError(f"No frame-verified moving sample after {attempts} attempts: {label}")

    def run(self):
        self.resize(960, 540)
        self.report["initial"] = self.stats()
        for mode in (False, True):
            self.taa(mode)
            for repeat in range(self.args.repeats):
                for si, step in enumerate(self.args.steps):
                    for oi, offset in enumerate(self.args.offsets):
                        label = f"{'on' if mode else 'off'}-r{repeat}-s{si}-p{oi}"
                        sample = self.moving_capture(offset, step, mode, label)
                        sample["repeat"] = repeat
                        self.report["samples"].append(sample)
                        print(json.dumps({"accepted": label, "frame": sample["profile"]["frame_number"]}), flush=True)
        if self.args.reference_manifest:
            frozen = json.loads(self.args.reference_manifest.read_text())
            for key in ("fixture", "offsets", "native_extent", "reference_extent", "graphics_api", "configuration"):
                if frozen[key] != self.report[key]: raise ValueError(f"Frozen reference mismatch: {key}")
            self.report["references"] = copy.deepcopy(frozen["references"])
            self.report["reference_manifest"] = str(self.args.reference_manifest)
            self.report["complete"] = True
            return self.report
        self.taa(True)
        for oi, offset in enumerate(self.args.offsets):
            self.pose(offset); self.wait(64, settled=True)
            reference = {"offset": offset, "settled": self.capture(f"settled-p{oi}"),
                         "identity": self.capture(f"identity-p{oi}", "temporal_difference")}
            self.wait(64, settled=True)
            reference["settled_repeat"] = self.capture(f"settled-repeat-p{oi}")
            self.report["references"].append(reference)
        self.taa(False); self.resize(1920, 1080)
        for oi, reference in enumerate(self.report["references"]):
            self.pose(reference["offset"]); self.wait(16)
            reference["spatial_a"] = self.capture(f"spatial-a-p{oi}")
            self.wait(16)
            reference["spatial_b"] = self.capture(f"spatial-b-p{oi}")
        self.report["complete"] = True
        return self.report

    def restore(self):
        self.taa(True)
        self.pose(0)
        self.command("window.resize", dict(zip(("width", "height"), self.original_size)))
        self.client.close()


def analyze(report):
    expected = {(offset, step, mode, repeat) for offset in report["offsets"]
                for step in report["steps"] for mode in (False, True)
                for repeat in range(report["repeats"])}
    observed = {(r["offset"], r["step_metres_per_update"], r["taa"], r["repeat"])
                for r in report["samples"]}
    if (observed != expected or len(report["samples"]) != len(expected) or
            {r["offset"] for r in report["references"]} != set(report["offsets"])):
        raise ValueError("Incomplete reference sweep; partial captures are not accepted metrics")
    references = {}
    reference_digest = hashlib.sha256()
    for item in report["references"]:
        offset = item["offset"]
        for key in ("settled", "identity", "settled_repeat", "spatial_a", "spatial_b"):
            reference_digest.update((ROOT / item[key]["output_path"]).read_bytes())
        for key in ("spatial_a", "spatial_b"):
            if Image.open(ROOT / item[key]["output_path"]).size != (1920, 1080):
                raise ValueError("Spatial reference has the wrong native extent")
        fixture = copy.deepcopy(report["fixture"])
        fixture["camera_position"][0] += offset
        identity_path = ROOT / item["identity"]["output_path"]
        ids, _, _, _ = alias.decode(alias.read_packet(identity_path))
        mapping = alias.identify_conveyors(identity_path, fixture)
        settled = luminance(ROOT / item["settled"]["output_path"])
        repeat = luminance(ROOT / item["settled_repeat"]["output_path"])
        spatial = (luminance(ROOT / item["spatial_a"]["output_path"], (960, 540)) +
                   luminance(ROOT / item["spatial_b"]["output_path"], (960, 540))) / 2
        masks = {name: dilate(ids == int(key)) for key, name in mapping.items()}
        references[offset] = (settled, repeat, spatial, masks, blur_control(spatial), blur_control(settled))
    measurements = []
    for sample in report["samples"]:
        settled, repeat, spatial, masks, blurred, blurred_settled = references[sample["offset"]]
        moving = luminance(ROOT / sample["capture"]["output_path"])
        for name, mask in masks.items():
            row = {k: sample[k] for k in ("offset", "step_metres_per_update", "taa", "repeat")}
            row["prelude_render_frames"] = sample["prelude_render_frames"]
            row.update({"object": name, "moving_vs_settled": quality(moving, settled, mask),
                        "moving_vs_spatial": quality(moving, spatial, mask),
                        "settled_vs_spatial": quality(settled, spatial, mask),
                        "settled_repeat_floor": quality(repeat, settled, mask),
                        "blurred_reference_control": quality(blurred, spatial, mask),
                        "blurred_settled_control": quality(blurred_settled, settled, mask)})
            row["motion_excess_rms"] = math.sqrt(max(0, row["moving_vs_settled"]["rms"]**2 -
                                                       row["settled_repeat_floor"]["rms"]**2))
            measurements.append(row)
    return {"schema": "kimpeanut.conveyor.reference.metrics.v2", "units": "linear display luminance [0,1]",
            "method": report["method"], "configuration": report["configuration"],
            "fixture": report["fixture"], "graphics_api": report["graphics_api"],
            "reference_set_sha256": reference_digest.hexdigest(),
            "native_extent": report["native_extent"], "reference_extent": report["reference_extent"],
            "offsets": report["offsets"], "steps": report["steps"], "repeats": report["repeats"],
            "measurements": measurements,
            "limits": "Primary target: frozen settled same-pose image. The finite 2x TAA-off spatial reference is a secondary diagnostic, not ground truth. Compare paired poses/speeds/repeats with error/detail guards and native temporal/coverage diagnostics.",
            "caveat": "Current GI5 lighting is included; 2x spatial reference is finite, not ground truth. Object support is reference ID dilated by 2 native pixels, including gaps/edges. Final-step moving samples are frame-verified; cadence between prelude updates is not fixed timestep."}


def compare(before, after):
    for key in ("schema", "units", "method", "configuration", "fixture", "graphics_api",
                "native_extent", "reference_extent", "offsets", "steps", "repeats", "reference_set_sha256"):
        if before.get(key) != after.get(key): raise ValueError(f"Unmatched measurement inputs: {key}")

    def index(report):
        return {(r["object"], r["offset"], r["step_metres_per_update"], r["repeat"]): r
                for r in report["measurements"] if r["taa"]}

    a, b = index(before), index(after)
    if set(a) != set(b) or not a: raise ValueError("Unmatched pose/speed/repeat/object samples")
    if any(abs(a[k]["prelude_render_frames"] - b[k]["prelude_render_frames"]) > 2 for k in a):
        raise ValueError("Moving prelude cadence differs by more than two render frames")
    objects = {}
    for name in sorted({k[0] for k in a}):
        keys = sorted(k for k in a if k[0] == name)
        results = {}
        for metric in ("rms", "gradient_rms"):
            x = np.array([a[k]["moving_vs_settled"][metric] for k in keys])
            y = np.array([b[k]["moving_vs_settled"][metric] for k in keys])
            difference = y - x
            # Resample camera-pose/speed/repeat observations, never individual pixels.
            rng = np.random.default_rng(1701)
            means = difference[rng.integers(0, len(keys), size=(2000, len(keys)))].mean(axis=1)
            results[metric] = {"before_mean": float(x.mean()), "after_mean": float(y.mean()),
                "change_percent": float(100 * (y.mean() / x.mean() - 1)) if x.mean() else None,
                "paired_difference_interval_95": np.quantile(means, [.025, .975]).tolist()}
        gain = np.array([b[k]["moving_vs_settled"]["reference_edge_gain"] for k in keys], dtype=float)
        results["after_edge_gain_median"] = float(np.nanmedian(gain))
        results["edge_contrast_retained"] = results["after_edge_gain_median"] >= .8
        results["reference_error_improved_beyond_repeat_variation"] = results["rms"]["paired_difference_interval_95"][1] < 0
        results["detail_error_not_increased"] = results["gradient_rms"]["after_mean"] <= results["gradient_rms"]["before_mean"]
        objects[name] = results
    return {"objects": objects, "interpretation": "Per-object errors against the frozen settled same-pose target. Require error reduction, non-increased gradient error and median settled-reference edge gain >=0.8, alongside native temporal/coverage diagnostics. The 0.8 contrast guard is an explicit fixture policy, not a calibrated perceptual threshold. The 2x spatial reference remains secondary. Bootstrap intervals are descriptive for this small fixture sample, not a population guarantee."}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pid", type=int)
    parser.add_argument("--tag", default="baseline")
    parser.add_argument("--offsets", type=float, nargs="+", default=[-.45, -.15, .15, .45])
    parser.add_argument("--steps", type=float, nargs="+", default=[.006, .024])
    parser.add_argument("--repeats", type=int, default=2)
    parser.add_argument("--configuration", choices=("Debug", "RelWithDebInfo"), default="RelWithDebInfo")
    parser.add_argument("--reference-manifest", type=Path, help="Reuse the baseline's frozen references for an after-fix run")
    parser.add_argument("--analyze", type=Path)
    parser.add_argument("--compare", nargs=2, type=Path, metavar=("BEFORE", "AFTER"))
    args = parser.parse_args()
    if args.compare:
        print(json.dumps(compare(*(json.loads(p.read_text()) for p in args.compare)), indent=2))
        return
    if args.analyze:
        report = json.loads(args.analyze.read_text())
        args.analyze.with_name("metrics.json").write_text(json.dumps(analyze(report), indent=2) + "\n")
        return
    if not args.pid or not re.fullmatch("[a-z0-9-]+", args.tag): parser.error("--pid and a lowercase tag are required")
    if (not 1 <= args.repeats <= 5 or len(args.offsets) > 8 or len(args.steps) > 4 or
            any(not math.isfinite(x) or abs(x) > .8 for x in args.offsets) or
            any(not math.isfinite(x) or not 0 < x <= .4 for x in args.steps)):
        parser.error("Use 1..5 repeats, at most 8 offsets within +/-0.8m and 4 positive steps <=0.4m")
    output = ROOT / "save/diagnostics/conveyor-reference" / args.tag
    if output.exists(): raise FileExistsError("Preserve existing evidence; choose a new tag")
    output.mkdir(parents=True)
    collector = Collector(args)
    try:
        report = collector.run()
    except Exception as error:
        collector.report["error"] = str(error)
        raise
    finally:
        try: collector.restore()
        finally: (output / "manifest.json").write_text(json.dumps(collector.report, indent=2) + "\n")
    result = analyze(report)
    (output / "metrics.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps({"report": str(output / "metrics.json"), "samples": len(report["samples"])}))


if __name__ == "__main__": main()
