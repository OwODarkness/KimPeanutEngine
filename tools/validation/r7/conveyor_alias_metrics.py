"""Collect and compare native object-ID/reprojected neighboring-frame diagnostics.

MCP launches/configures the runtime first. Disconnect it for the bounded timed
replay, which is not exposed by MCP. PNGs are packed data; never resize them.
"""

from __future__ import annotations

import argparse
import importlib.util
import json
import math
from pathlib import Path
import re
import socket
import time

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[3]
HERE = Path(__file__).resolve().parent


def module(name, path):
    spec = importlib.util.spec_from_file_location(name, ROOT / path)
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


def decode(rgba):
    pixels = np.asarray(rgba, dtype=np.uint16)
    if pixels.ndim != 3 or pixels.shape[2] != 4:
        raise ValueError("Expected native RGBA packed diagnostic")
    identity = pixels[:, :, 2] | ((pixels[:, :, 3] & 63) << 8)
    status = pixels[:, :, 3] >> 6
    if np.any(status > 2) or np.any((status == 0) & (identity != 0)):
        raise ValueError("Invalid packed temporal status/ID; resized or ordinary color image?")
    delta = (pixels[:, :, 0] | (pixels[:, :, 1] << 8)).astype(np.float64) * (2 / 65535) - 1
    edge = np.zeros(identity.shape, dtype=bool)
    for axis in (0, 1):
        changed = np.diff(identity, axis=axis) != 0
        if axis == 0:
            edge[1:] |= changed
            edge[:-1] |= changed
        else:
            edge[:, 1:] |= changed
            edge[:, :-1] |= changed
    return identity, status, delta, edge


def read_packet(path):
    image = Image.open(path)
    if image.mode != "RGBA":
        raise ValueError("Packed diagnostics require the original RGBA PNG")
    return np.asarray(image)


def project(points, fixture, width, height):
    pitch, yaw = np.radians(fixture["camera_rotation"][:2])
    forward = np.array([math.cos(pitch) * math.cos(yaw), math.sin(pitch), math.cos(pitch) * math.sin(yaw)])
    right = np.cross(forward, [0, 1, 0]); right /= np.linalg.norm(right)
    up = np.cross(right, forward)
    d = np.asarray(points) - fixture["camera_position"]
    depth = d @ forward
    fov = fixture.get("field_of_view_degrees", 58)
    if not 1 <= fov <= 179:
        raise ValueError("Invalid vertical field of view")
    tangent = math.tan(math.radians(fov) / 2)
    return np.stack(((1 + (d @ right) / (depth * tangent * width / height)) * width / 2,
                     (1 - (d @ up) / (depth * tangent)) * height / 2), axis=1)


def identify_conveyors(path, fixture):
    from PIL import ImageDraw
    pixels = read_packet(path)
    identity, status, _, _ = decode(pixels)
    height, width = identity.shape
    total = np.bincount(identity.ravel(), minlength=16384)
    level = json.loads((ROOT / "asset" / fixture["level"]).read_text())
    mapping = {}
    for obj in level["objects"]:
        if not obj["id"].startswith("Conveyor row"):
            continue
        transform = obj["transform"]
        yaw = math.radians(transform["rotation_degrees"][1])
        corners = []
        for x, z in ((-1.32, -2.35), (1.32, -2.35), (1.32, 2.35), (-1.32, 2.35)):
            corners.append(np.array([x * math.cos(yaw) + z * math.sin(yaw), .02,
                                     -x * math.sin(yaw) + z * math.cos(yaw)]) + transform["position"])
        quad = project(corners, fixture, width, height)
        mask_image = Image.new("1", (width, height))
        ImageDraw.Draw(mask_image).polygon([tuple(p) for p in quad], fill=1)
        mask = np.asarray(mask_image) & (status > 0)
        counts = np.bincount(identity[mask], minlength=16384)
        # A conveyor is localized in its own projected polygon; floor/walls are not.
        candidates = [i for i in np.flatnonzero(counts) if i and counts[i] / max(total[i], 1) > .4]
        if not candidates:
            raise RuntimeError(f"Could not establish ID correspondence: {obj['id']}")
        selected = max(candidates, key=lambda i: counts[i])
        if str(selected) in mapping:
            raise RuntimeError("Ambiguous conveyor ID mapping; reject metrics")
        mapping[str(selected)] = obj["id"]
    if len(mapping) != fixture["conveyor_instances"]:
        raise RuntimeError("Not all conveyors mapped")
    return mapping


def summarize(manifest):
    mapping = identify_conveyors(ROOT / manifest["captures"][0]["output_path"], manifest["fixture"])
    buckets = {}
    for capture in manifest["captures"]:
        rgba = read_packet(ROOT / capture["output_path"])
        identity, status, delta, edge = decode(rgba)
        stage = capture["stage"]
        for key, name in mapping.items():
            selected = identity == int(key)
            retained = selected & (status == 1)
            rejected = selected & (status == 2)
            bucket = buckets.setdefault((stage, name), {"error": [], "edge": [], "rejected": 0, "count": 0})
            bucket["error"].append(delta[retained])
            bucket["edge"].append(delta[retained & edge])
            bucket["rejected"] += int(rejected.sum())
            bucket["count"] += int(selected.sum())
    initial = manifest.get("initial", {})
    result = {"mapping": mapping, "stages": {}, "fixture": manifest["fixture"],
              "motion_cycles": manifest.get("motion_cycles", 1),
              "viewport": [initial.get("viewport_width"), initial.get("viewport_height")],
              "graphics_api": initial.get("graphics_api"),
              "sample_counts": {stage: sum(c["stage"] == stage for c in manifest["captures"])
                                for stage in ("static", "moving", "settled")},
              "units": "delta of Reinhard-compressed linear luminance [0,1]",
              "method": "Native current TAA vs previous submitted TAA, motion reprojection, exact ID and depth validation; no video alignment",
              "caveat": "Instability/rejection diagnostics. Pair with spatial reference error to guard against blur; not a standalone alias score."}
    for (stage, name), bucket in buckets.items():
        values = np.concatenate(bucket["error"])
        edges = np.concatenate(bucket["edge"])
        result["stages"].setdefault(stage, {})[name] = {
            "retained_samples": int(len(values)), "current_object_samples": bucket["count"],
            "neighbor_rms": float(np.sqrt(np.mean(values**2))) if len(values) else None,
            "neighbor_mae": float(np.abs(values).mean()) if len(values) else None,
            "neighbor_abs_p95": float(np.quantile(np.abs(values), .95)) if len(values) else None,
            "edge_neighbor_rms": float(np.sqrt(np.mean(edges**2))) if len(edges) else None,
            "coverage_rejection_fraction": bucket["rejected"] / max(bucket["count"], 1)}
    return result


def compare(before, after):
    if before.get("motion_cycles", 1) != after.get("motion_cycles", 1):
        raise ValueError("Unmatched camera motion frequency")
    for key in ("fixture", "viewport", "graphics_api", "units", "method"):
        if before.get(key) != after.get(key):
            raise ValueError(f"Unmatched before/after inputs: {key}")
    a, b = before["stages"]["moving"], after["stages"]["moving"]
    if set(a) != set(b): raise ValueError("Conveyor set changed")
    results = {}
    for name in a:
        results[name] = {}
        for metric in ("neighbor_rms", "neighbor_abs_p95", "edge_neighbor_rms", "coverage_rejection_fraction"):
            x, y = a[name][metric], b[name][metric]
            results[name][metric] = {"before": x, "after": y,
                                    "change_percent": 100 * (y / x - 1) if x and y is not None else None}
    return {"scope": "Matched per-conveyor moving windows; lower instability/rejection requires a spatial-detail guard", "objects": results}


def collect(args):
    if not re.fullmatch(r"[a-z0-9-]+", args.tag):
        raise ValueError("Use a lowercase alphanumeric tag")
    output = ROOT / "save/diagnostics/conveyor-alias" / args.tag
    if output.exists():
        raise FileExistsError("Preserve existing before/after evidence; use a new tag")
    windows = module("alias_windows", "tools/validation/cluster_geometry/cg0_runtime.py")
    # Let the desktop tool finish restoring focus before selecting the engine.
    time.sleep(1.5)
    user, handle = windows.window(args.pid)
    if user.GetForegroundWindow() != handle:
        raise RuntimeError("Expected the GLFW30 window foreground on Default")
    replay = module("alias_replay", "tools/validation/r6/runtime_replay.py")
    client = replay.RuntimeClient("127.0.0.1", args.port, buffering=65536, poll_seconds=.001)
    client.socket.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    fixture = json.loads((HERE / "conveyor_fixture.json").read_text())
    report = {"fixture": fixture, "tag": args.tag, "captures": [], "stages": {}, "desktop": "Default"}
    report["motion_cycles"] = args.motion_cycles
    output.mkdir(parents=True)
    camera = None

    def command(name, values=None):
        return client.command(name, values or {})["data"]

    def pose(offset=0):
        p, r = fixture["camera_position"], fixture["camera_rotation"]
        values = {"id": camera["id"], "generation": camera["generation"]}
        values.update({f"local_position_{axis}": float(value) + 1e-8 for axis, value in zip("xyz", [p[0] + offset, *p[1:]])})
        values.update({f"local_{axis}": float(value) + 1e-8 for axis, value in zip(("pitch", "yaw", "roll"), r)})
        command("actor.transform.set", values)

    try:
        actors = replay.flatten_actor_page(command("actor.list", {"offset": 0, "limit": 2, "name_contains": fixture["camera_actor"]}))
        if len(actors) != 1: raise RuntimeError("Expected one conveyor camera")
        camera = actors[0]
        pose()
        deadline = time.monotonic() + 12
        while True:
            report["initial"] = command("stats", {"json": True})
            if report["initial"].get("pass.raster/taa/temporal_aa_resolve.metric.stationary_samples", 0) >= 64:
                break
            if time.monotonic() > deadline: raise TimeoutError("Stationary warm-up did not finish")
            time.sleep(.05)
        initial = report["initial"]
        if (not initial["temporal_aa_effective"] or initial["path_trace_active"] or
                initial.get("pass.raster/lighting/compose.metric.gi_effective_mode") != 3 or
                not initial["textures_tracked_residency_complete"] or initial["last_required_graph_failure.valid"]):
            raise RuntimeError("Expected ready GI5 mode 3 / TAA-on / PT-off / complete residency")
        for stage, seconds, limit in (("static", 1.5, 6), ("moving", 6., 24), ("settled", 1.5, 6)):
            if stage == "settled":
                pose(); time.sleep(1.5)
            started, next_capture, pending, index = time.monotonic(), 0., None, 0
            foreground_observations = {"focused": 0, "background": 0}
            while (elapsed := time.monotonic() - started) < seconds or pending:
                foreground = user.GetForegroundWindow() == handle
                foreground_observations["focused" if foreground else "background"] += 1
                if user.IsIconic(handle) or not user.IsWindowVisible(handle):
                    raise RuntimeError("Engine hidden or minimized; reject capture window")
                if args.require_foreground and not foreground:
                    raise RuntimeError("Engine lost foreground; reject capture window")
                if stage == "moving" and elapsed < seconds:
                    pose(.8 * math.sin(2 * math.pi * args.motion_cycles * elapsed / seconds))
                if pending is None and elapsed >= next_capture and index < limit and elapsed < seconds:
                    path = f"save/screenshots/validation/conveyor-alias-{args.tag}-{stage}-{index:02}.png"
                    pending = client.request({"op": "execute", "command": "render.screenshot",
                                              "arguments": {"view": "temporal_difference", "path": path}})
                    next_capture = elapsed + seconds / limit
                    index += 1
                if pending:
                    if pending["status"] == "pending":
                        pending = client.request({"op": "poll", "request_id": pending["request_id"]})
                    if pending["status"] != "pending":
                        if pending["status"] != "success": raise RuntimeError(str(pending))
                        if not pending["data"].get("render_frame_number") or not pending["data"].get("submission_serial"):
                            raise RuntimeError("Capture has no native frame/submission provenance")
                        report["captures"].append({"stage": stage, "seconds": elapsed,
                                                   "foreground": foreground, **pending["data"]})
                        pending = None
                time.sleep(.001)
                if elapsed > seconds + 15: raise TimeoutError("Diagnostic readback did not finish")
            report["stages"][stage] = command("stats", {"json": True})
            report.setdefault("foreground_observations", {})[stage] = foreground_observations
            observed = report["stages"][stage]
            if (not observed["temporal_aa_effective"] or observed["path_trace_active"] or
                    observed.get("pass.raster/lighting/compose.metric.gi_effective_mode") != 3 or
                    observed["last_required_graph_failure.valid"] or
                    any(observed[k] != initial[k] for k in ("viewport_width", "viewport_height", "graphics_api"))):
                raise RuntimeError("Runtime mode, graph or extent changed during comparison")
            print(json.dumps({"stage": stage, "captures": index}), flush=True)
    finally:
        try:
            if camera: pose()
        finally:
            client.close()
            (output / "manifest.json").write_text(json.dumps(report, indent=2) + "\n")
    metrics = summarize(report)
    (output / "metrics.json").write_text(json.dumps(metrics, indent=2) + "\n")
    print(json.dumps({"objects": len(metrics["mapping"]), "report": str(output / "metrics.json")}))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pid", type=int)
    parser.add_argument("--port", type=int, default=37373)
    parser.add_argument("--tag", default="before")
    parser.add_argument("--motion-cycles", type=int, choices=range(1, 9), default=1,
                        help="Number of camera oscillations in the six-second moving window")
    parser.add_argument("--require-foreground", action="store_true", help="Reject any focus interruption; native image diagnostics otherwise record focus transitions")
    parser.add_argument("--analyze", type=Path, help="Analyze an existing manifest without runtime access")
    parser.add_argument("--compare", nargs=2, type=Path, metavar=("BEFORE", "AFTER"), help="Compare metrics JSON files")
    args = parser.parse_args()
    if args.compare:
        print(json.dumps(compare(*(json.loads(path.read_text()) for path in args.compare)), indent=2))
    elif args.analyze:
        result = summarize(json.loads(args.analyze.read_text()))
        args.analyze.with_name("metrics.json").write_text(json.dumps(result, indent=2) + "\n")
        print(json.dumps(result, indent=2))
    elif args.pid is not None:
        collect(args)
    else:
        parser.error("--pid or --analyze is required")


if __name__ == "__main__":
    main()
