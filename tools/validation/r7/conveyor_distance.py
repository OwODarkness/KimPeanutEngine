"""Collect local TAA timings, lateral sweeps or a far-to-close approach.

Launch GI5 through MCP and disconnect it before the timed IPC replay.
The replay keeps the visible engine behind other windows on Default.
"""

import argparse
import json
from pathlib import Path

import numpy as np

from conveyor_alias_metrics import project
from conveyor_reference_metrics import Collector, ROOT, SAMPLES

APPROACH_CHECKPOINTS = (20, 36, 52, 68, 80)


def deck_points(fixture):
    level = json.loads((ROOT / "asset" / fixture["level"]).read_text())
    x, z = np.meshgrid(np.linspace(-.96, .96, 32), np.linspace(-1.86, 1.86, 56))
    decks = []
    for obj in level["objects"]:
        if not obj["id"].startswith("Conveyor row"):
            continue
        transform = obj["transform"]
        yaw = np.radians(transform["rotation_degrees"][1])
        decks.append(np.stack((x * np.cos(yaw) + z * np.sin(yaw), np.full_like(x, .02),
                               z * np.cos(yaw) - x * np.sin(yaw)), axis=-1) + transform["position"])
    return np.array(decks).reshape(-1, 3)


def quality(report, reference):
    """Track interior bands in deck space and compare slats at center crossings."""
    import cv2

    fixture = report["fixture"]
    points = deck_points(fixture)
    bands, gradients = [], []
    expected = reference["fixed_state"]
    size = expected["viewport_width"], expected["viewport_height"]
    for sample in [{"offset": 0, "capture": reference}, *report["frames"]]:
        frame = cv2.imread(str(ROOT / sample["capture"]["output_path"]), cv2.IMREAD_GRAYSCALE)
        if frame is None or frame.shape != size[::-1]:
            raise ValueError("Expected matching native captures")
        position = np.array(fixture["camera_position"], dtype=float)
        position[0] += sample["offset"]
        uv = project(points, dict(fixture, camera_position=position), *size).reshape(-1, 32, 2)
        uv = uv.astype(np.float32) - .5

        def track(data):
            return cv2.remap(data, uv, None, cv2.INTER_LINEAR,
                             borderMode=cv2.BORDER_CONSTANT, borderValue=np.nan).reshape(-1, 32 * 56)

        gray = frame.astype(np.float32)
        bands.append(track(cv2.blur(gray, (5, 5))))
        if sample["offset"] == 0:
            gradients.append(track(np.gradient(gray, axis=0)))
    rms = np.sqrt(np.nanmean(np.var(bands[1:], axis=0), axis=1))
    settled, moving = gradients[0], np.array(gradients[1:])
    gain = np.nanmean(settled * moving, axis=(0, 2)) / np.nanmean(settled**2, axis=1)
    error = np.sqrt(np.nanmean((settled - moving)**2, axis=(0, 2)))
    return dict(rms=rms.tolist(), gain=gain.tolist(), gradient_error=error.tolist())


def compare(paths, fov=58):
    before, after = [json.loads(path.read_text()) for path in paths]
    if "checkpoints" in before or "checkpoints" in after:
        for key in ("start", "end", "step_metres", "configuration"):
            if before[key] != after[key]:
                raise ValueError(f"Unmatched approach {key}")
        for old, new in zip(before["checkpoints"], after["checkpoints"], strict=True):
            for key in ("index", "camera_position", "camera_rotation"):
                if old[key] != new[key]:
                    raise ValueError(f"Unmatched checkpoint {key}")
            new["reference"] = old["reference"]
        paired = [list(approach_quality(report, fov)) for report in (before, after)]
        values = [np.concatenate([sample["band_rms"] for sample in run if sample["elapsed_frames"] == 0])
                  for run in paired]
        print("Mean moving band RMS", values[0].mean(), "to", values[1].mean(),
              "improved", np.sum(values[1] < values[0]), "of", values[0].size)
        paths[1].with_name(f"paired-{fov:g}.json").write_text(json.dumps(paired, allow_nan=False))
        return
    if (before["fixture"] != after["fixture"] or
            [f["offset"] for f in before["frames"]] != [f["offset"] for f in after["frames"]]):
        raise ValueError("Expected identical camera paths")
    for path, report in zip(paths, (before, after)):
        values = quality(report, before["reference"])
        path.with_name(path.stem + "-quality.json").write_text(json.dumps(values, allow_nan=False))
        print(path, "band RMS", np.mean(values["rms"]), "front gain", np.mean(values["gain"][:4]),
              "front gradient RMS", np.mean(values["gradient_error"][:4]))


def approach_quality(report, fov=58):
    """Measure broad-band error and correlated slat contrast at matching poses."""
    import cv2

    if tuple(c["index"] for c in report["checkpoints"]) != APPROACH_CHECKPOINTS:
        raise ValueError("Incomplete approach checkpoints")
    points = deck_points(report["start"])
    for check in report["checkpoints"]:
        origin = check["moving"]["capture"]
        size = tuple(check["reference"]["fixed_state"][k] for k in ("viewport_width", "viewport_height"))
        pose = dict(check, field_of_view_degrees=fov)
        uv = project(points, pose, *size).reshape(-1, 32, 2).astype(np.float32) - .5
        # Zoom can move entire rows off screen. Require a majority of each deck.
        inside = ((uv >= 0) & (uv < np.subtract(size, 1))).all(axis=2)
        visible = inside.reshape(-1, 32 * 56).mean(axis=1) >= .5
        indices = np.flatnonzero(visible)
        if not indices.size:
            raise ValueError("No visible conveyor interiors at this pose")

        def signals(capture):
            frame = cv2.imread(str(ROOT / capture["output_path"]), cv2.IMREAD_GRAYSCALE)
            if frame is None or frame.shape != size[::-1]:
                raise ValueError("Expected matching native captures")
            gray = frame.astype(np.float32)
            return [cv2.remap(data, uv, None, cv2.INTER_LINEAR, borderMode=cv2.BORDER_CONSTANT,
                              borderValue=np.nan).reshape(-1, 32 * 56)[visible]
                    for data in (cv2.blur(gray, (5, 5)), np.gradient(gray, axis=0))]

        bands, gradient = signals(check["reference"])
        for sample in [origin, *check["hold"]]:
            current, edges = signals(sample)
            rms = np.sqrt(np.nanmean((current - bands)**2, axis=1))
            gradient_error = np.sqrt(np.nanmean((edges - gradient)**2, axis=1))
            gain = np.nanmean(edges * gradient, axis=1) / np.nanmean(gradient**2, axis=1)
            elapsed = sample["render_frame_number"] - origin["render_frame_number"]
            near = indices // 4 == indices[0] // 4
            print(check["index"], elapsed, "band RMS", rms.mean(), "nearest row gains", gain[near],
                  "gradient RMS", gradient_error[near].mean())
            yield dict(index=check["index"], elapsed_frames=elapsed, band_rms=rms.tolist(),
                       field_of_view_degrees=fov, deck_indices=indices.tolist(),
                       gradient_gain=gain.tolist(), gradient_error=gradient_error.tolist())


def timings(session, extent, approach_step=None):
    session.wait(120, settled=True)
    samples = {}
    for update in range(500):
        if approach_step is None:
            session.pose(0.8 - abs(update % 16 - 8) * 0.2)
        else:
            if update and update % 80 == 0:
                session.pose(0)
                session.wait(64, settled=True)
            session.pose((update % 80 + 1) * approach_step)
        # The GPU graph and its stationary metric are published together,
        # several frames after the CPU camera transform.
        for _ in range(4):
            stats = session.stats()
            if update < 12 or stats.get(SAMPLES) != 0 or stats.get("graph.gpu_coverage") != "complete":
                continue
            if not (stats["temporal_aa_effective"] and stats["ray_query_shadows_active"] and
                    stats["temporal_aa_history_valid"] and
                    (stats["viewport_width"], stats["viewport_height"]) == extent):
                raise RuntimeError("TAA history, hybrid shadows or viewport changed during the run")
            samples[stats["gpu_frame_number"]] = [
                stats["pass.raster/taa/temporal_aa_resolve.gpu_ms"], stats["total_gpu_ms"]]
            break
        if len(samples) >= 80:
            break
    if len(samples) < 60:
        raise RuntimeError(f"Only {len(samples)} distinct moving frames")
    quantiles = np.percentile(list(samples.values()), [50, 95], axis=0)
    return {"taa_ms_p50_p95": quantiles[:, 0].tolist(), "gpu_ms_p50_p95": quantiles[:, 1].tolist(),
            "moving_frames": samples}


def sweep(session, name):
    reference = session.capture(f"{name}-settled")
    frames = []
    for index in range(32):
        offset = 0.8 - abs(index % 16 - 8) * 0.2
        session.pose(offset)
        capture = session.command("render.screenshot", {
            "view": "scene_color", "path": session.path(f"{name}-{index:03d}")})
        frames.append({"offset": offset, "capture": capture})
    return {"reference": reference, "frames": frames}


class ApproachCollector(Collector):
    """Use distance along the approach in metres as the reference collector offset."""

    def set_path(self, end):
        position, rotation = end
        delta = np.subtract(position, self.fixture["camera_position"])
        self.distance = float(np.linalg.norm(delta))
        self.direction = delta / self.distance
        angles = np.subtract(rotation, self.fixture["camera_rotation"])
        self.turn = ((angles + 180) % 360 - 180) / self.distance

    def position(self, offset):
        if offset == 0:
            return super().position(0)
        return (self.fixture["camera_position"] + self.direction * offset).tolist()

    def pose_arguments(self, offset):
        args = super().pose_arguments(offset)
        if offset:
            for axis, change in zip(("pitch", "yaw", "roll"), self.turn * offset):
                args[f"local_{axis}"] += float(change)
        return args


def approach(session, end, output):
    session.set_path(end)
    step = session.distance / 80
    result = dict(start=session.fixture, end=end, step_metres=step, frames=[], checkpoints=[],
                  rejected_attempts=session.report["rejected_attempts"])
    for i in range(0 if session.args.checkpoints_only else 81):
        session.pose(step * i)
        result["frames"].append(session.command("render.screenshot", {
            "view": "scene_color", "path": session.path(f"approach-{i:03d}")}))
    for i in APPROACH_CHECKPOINTS:
        offset = i * step
        try:
            moving = session.moving_capture(offset, step, True, f"move-{i}", prelude=6, attempts=16)
        except RuntimeError:
            (output / "partial.json").write_text(json.dumps(result, indent=2))
            raise
        hold = []
        if i == 80:
            for j in range(6):
                capture = session.command("render.screenshot", {
                    "view": "scene_color", "path": session.path(f"hold-{j}")})
                hold.append(capture)
        session.wait(64, settled=True)
        reference = session.capture(f"settled-{i}")
        if not np.allclose([reference["fixed_state"][f"path_trace_camera_{k}"] for k in "xyz"],
                           session.position(offset), atol=2e-6, rtol=0):
            raise ValueError("Reference camera changed")
        result["checkpoints"].append(dict(index=i, moving=moving, hold=hold, reference=reference,
                                          camera_position=session.position(offset),
                                          camera_rotation=(session.fixture["camera_rotation"] +
                                                           session.turn * offset).tolist()))
        print("Verified", i, flush=True)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compare", type=Path, nargs=2, metavar=("BEFORE", "AFTER"),
                        help="Compare two sweep JSON files offline using OpenCV")
    parser.add_argument("--analyze-approach", type=Path, help="Measure a captured approach using OpenCV")
    parser.add_argument("--approach-fov", type=float, default=58,
                        help="Vertical FOV in degrees for offline approach analysis after camera zoom")
    parser.add_argument("--pid", type=int)
    parser.add_argument("--tag")
    parser.add_argument("--timing", action="store_true")
    parser.add_argument("--checkpoints-only", action="store_true",
                        help="Skip the illustrative 81-pose clip for --view approach")
    parser.add_argument("--view", choices=["overview", "far", "both", "approach"], default="both")
    parser.add_argument("--configuration", choices=["Debug", "RelWithDebInfo"], default="RelWithDebInfo")
    parser.set_defaults(steps=[.2], offsets=[0.0], repeats=2, background=True)
    args = parser.parse_args()
    if args.analyze_approach:
        path = args.analyze_approach
        measurements = list(approach_quality(json.loads(path.read_text()), args.approach_fov))
        path.with_name(path.stem + "-quality.json").write_text(json.dumps(measurements, allow_nan=False))
        return
    if args.compare:
        return compare(args.compare, args.approach_fov)
    if not args.pid or not args.tag:
        parser.error("Capture requires --pid and --tag")
    if not args.tag.replace("-", "").isalnum() or (args.timing and args.configuration != "RelWithDebInfo"):
        parser.error("Use an alphanumeric tag and RelWithDebInfo for timing")
    if args.checkpoints_only and (args.view != "approach" or args.timing):
        parser.error("--checkpoints-only requires an approach capture")
    output = ROOT / "save/diagnostics/conveyor-distance" / args.tag
    output.mkdir(parents=True)
    session = ApproachCollector(args) if args.view == "approach" else Collector(args)
    original = session.command("actor.query", {k: session.camera[k] for k in ("id", "generation")})
    views = {
        "overview": (session.fixture["camera_position"], session.fixture["camera_rotation"]),
        "far": ([1.788793, 50.069, 40.00697], [-34.9, 264.2002, 0]),
    }
    if args.view == "approach":
        views["approach"] = views["far"]
    try:
        if not session.stats()["temporal_aa_effective"]:
            raise RuntimeError("Start the conveyor fixture with TAA enabled")
        for name, (position, rotation) in views.items():
            if args.view not in ("both", name):
                continue
            session.fixture.update(camera_position=position, camera_rotation=rotation)
            session.pose(0)
            stats = session.wait(64, settled=True)
            extent = stats["viewport_width"], stats["viewport_height"]
            camera = [stats[f"path_trace_camera_{axis}"] for axis in "xyz"]
            if not np.allclose(position, camera, rtol=0, atol=1e-5):
                raise RuntimeError("Camera moved during warm-up")
            if args.timing and name == "approach":
                session.set_path(views["overview"])
                result = timings(session, extent, session.distance / 80)
                result.update(end=views["overview"], step_metres=session.distance / 80)
            elif name == "approach":
                result = approach(session, views["overview"], output)
            else:
                result = timings(session, extent) if args.timing else sweep(session, name)
            result.update(fixture=session.fixture, configuration=args.configuration,
                          shader=session.report["source_sha256"][str(Path("asset/shader/temporal_aa.frag"))],
                          revision=session.report["revision"], initial=stats)
            (output / f"{name}.json").write_text(json.dumps(result, indent=2))
            print(name, stats["viewport_width"], stats["viewport_height"],
                  result.get("taa_ms_p50_p95", "captured"), flush=True)
    finally:
        session.fixture["camera_position"] = [original[f"root.local.position.{k}"] for k in "xyz"]
        session.fixture["camera_rotation"] = [original[f"root.local.rotation.{k}"] for k in ("pitch", "yaw", "roll")]
        try:
            session.pose(0)
        finally:
            session.client.close()


if __name__ == "__main__":
    main()
