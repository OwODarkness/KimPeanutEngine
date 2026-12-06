#!/usr/bin/env python3
"""Guarded PT-off GI5 snapshots and paired performance windows.

Launch and focus the visible runtime through MCP first. Disconnect its command
client before using this continuous sampler. Generated variants/captures/reports
are ignored artifacts; this script never starts or stops the engine.
"""

from __future__ import annotations

import argparse
import ctypes
import hashlib
import importlib.util
import json
import math
import socket
import subprocess
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
module = importlib.util.spec_from_file_location("runtime_replay", ROOT / "tools/validation/r6/runtime_replay.py")
replay = importlib.util.module_from_spec(module)
module.loader.exec_module(replay)
PREFIX = "pass.raster/lighting/"
POSES = {
    "cornell": (1, (0., 2.65, 5.5), (0., -90., 0.)),
    "sponza": (3, (10.80743, 1.59222, 0.), (0., 180., 0.)),
    "sponza259": (3, (10.80743, 1.59222, 0.), (0., 180., 0.)),
    "offscreen": (6, (0., 1.7, 5.), (-10., -90., 0.)),
    "thinwall": (8, (1.5, 1.5, .5), (-10., -90., 0.)),
}


def write(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def prepare():
    files = subprocess.check_output(["git", "ls-files", "asset/pipeline"], cwd=ROOT, text=True).splitlines()
    records = {}
    for mode in ("quality-current", "quality-shadow-reference", "quality-shadow-oracle", "world", "screen", "shadow-reference", "off"):
        target = ROOT / "asset/pipeline/validation" / ("gi5-" + mode)
        hashes = {}
        for file in files:
            source = ROOT / file
            if source.suffix != ".renderpipeline":
                continue
            relative = source.relative_to(ROOT / "asset/pipeline")
            value = json.loads(source.read_text(encoding="utf-8-sig"))
            if relative.as_posix() in ("features/realtime_gi/world_probes.renderpipeline", "features/realtime_gi/world_probes_cornell.renderpipeline"):
                params = value["interface"]["parameters"]
                params["rotate_sequence"]["default"] = not mode.startswith("quality-")
                params["area_shadow_reconstruction"]["default"] = mode not in ("quality-shadow-reference", "shadow-reference")
                params["area_shadow_reference"]["default"] = mode == "quality-shadow-oracle"
            if mode == "screen" and relative.as_posix() in ("raster/gi5.renderpipeline", "raster/gi5_cornell.renderpipeline"):
                value["components"]["lighting"]["parameters"]["requested_mode"] = 2
            destination = target / relative
            write(destination, value)
            hashes[relative.as_posix()] = hashlib.sha256(destination.read_bytes()).hexdigest()
        root = "gi0.renderpipeline" if mode == "off" else "gi5.renderpipeline"
        records[mode] = {"root": "pipeline/" + (target / root).relative_to(ROOT / "asset/pipeline").as_posix(), "source_hashes": hashes}
    write(ROOT / "build/gi5-validation-variants.json", records)
    print(json.dumps({k: v["root"] for k, v in records.items()}))


def percentile(values, fraction):
    values = sorted(values)
    position = (len(values) - 1) * fraction
    lo, hi = math.floor(position), math.ceil(position)
    return values[lo] + (values[hi] - values[lo]) * (position - lo)


def groups(stats):
    names = {
        "direct_source": ["source/gi_lighting"],
        "area_visibility": ["area_trace", "area_resolve"],
        "fallback": ["trace"],
        "screen_probes": ["place", "probe_trace", "angular_filter", "integrate", "gather", "acceptance"],
        "world": ["world_trace", "world_irradiance", "world_distance", "world_query"],
        "reconstruction": ["temporal", "filter_x", "filter_y", "resolve", "compose"],
    }
    result = {}
    for name, passes in names.items():
        for clock in ("gpu_ms", "cpu_ms"):
            result[name + "." + clock] = sum(stats.get(PREFIX + p + "." + clock) or 0 for p in passes)
    result["gi_passes.gpu_ms"] = sum(result[k + ".gpu_ms"] for k in ("fallback", "screen_probes", "world", "reconstruction"))
    result["gi_passes.cpu_ms"] = sum(result[k + ".cpu_ms"] for k in ("fallback", "screen_probes", "world", "reconstruction"))
    return result


class Session:
    def __init__(self, args):
        self.args = args
        # Bytewise unbuffered readline would dominate a subsecond response test.
        self.client = replay.RuntimeClient("127.0.0.1", args.port, buffering=65536 if args.operation == "response" else 0)
        self.client.socket.settimeout(5)
        if args.operation == "response":
            self.client.socket.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.window = self.find_window(args.pid)
        self.expected_camera = POSES[args.fixture]

    @staticmethod
    def find_window(pid):
        user = ctypes.windll.user32
        windows = []
        callback = ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)

        def visit(handle, unused):
            actual = ctypes.c_ulong()
            user.GetWindowThreadProcessId(ctypes.c_void_p(handle), ctypes.byref(actual))
            name = ctypes.create_unicode_buffer(64)
            user.GetClassNameW(ctypes.c_void_p(handle), name, 64)
            if actual.value == pid and name.value == "GLFW30":
                windows.append(handle)
            return True

        user.EnumWindows(callback(visit), 0)
        if len(windows) != 1:
            raise RuntimeError("Expected one PID-owned GLFW30 window")
        return ctypes.c_void_p(windows[0])

    def command(self, name, arguments=None):
        return self.client.command(name, arguments or {})["data"]

    def stats(self):
        if ctypes.windll.user32.IsIconic(self.window):
            raise RuntimeError("Minimized runtime; reject sample window")
        value = self.command("stats", {"json": True})
        if value.get("path_tracing_enabled") or value.get("path_trace_active"):
            raise RuntimeError("Path tracing must remain disabled")
        if value.get("last_required_graph_failure.valid"):
            raise RuntimeError("Required graph failure")
        if (value["viewport_width"], value["viewport_height"]) != (self.args.width, self.args.height):
            raise RuntimeError("Viewport changed: " + str((value["viewport_width"], value["viewport_height"])))
        return value

    def set_pose(self, actor, position, rotation):
        def fp(value):
            return value + 1e-8 if float(value).is_integer() else value

        arguments = {"id": actor, "generation": 0}
        arguments.update({"local_position_" + axis: fp(value) for axis, value in zip("xyz", position)})
        arguments.update({"local_" + axis: fp(value) for axis, value in zip(("pitch", "yaw", "roll"), rotation)})
        result = self.command("actor.transform.set", arguments)
        if actor == POSES[self.args.fixture][0]:
            self.expected_camera = (actor, position, rotation)
        return result

    def camera(self):
        actor, position, rotation = self.expected_camera
        value = self.command("actor.query", {"id": actor, "generation": 0})
        for axis, expected in zip("xyz", position):
            if abs(value["root.world.position." + axis] - expected) > .002:
                raise RuntimeError("Camera position changed")
        for axis, expected in zip(("pitch", "yaw", "roll"), rotation):
            if abs((value["root.world.rotation." + axis] - expected + 180) % 360 - 180) > .002:
                raise RuntimeError("Camera rotation changed")
        return value

    def setup(self):
        settings = json.loads((ROOT / "tools/validation/r6/sponza_motion_fixture.json").read_text(encoding="utf-8"))["path_tracing"]
        settings.update(enabled=False, hybrid_ray_query_shadows=True)
        self.command("render.path_tracing.configure", settings)
        self.command("render.temporal_aa.configure", {"enabled": self.args.operation == "sample", "history_weight": .9})
        self.set_pose(*POSES[self.args.fixture])

    def fit_extent(self):
        width, height = 2316, 1327
        for attempt in range(12):
            initial = self.command("stats", {"json": True})
            before, gpu_before = initial["frame_number"], initial["gpu_frame_number"]
            self.command("window.resize", {"width": width, "height": height})
            started = time.monotonic()
            deadline = started + 15
            while time.monotonic() < deadline:
                value = self.command("stats", {"json": True})
                if value["frame_number"] >= before + 10 and value["gpu_frame_number"] >= gpu_before + 10 and time.monotonic() - started >= .75:
                    break
                time.sleep(.01)
            else:
                raise TimeoutError("Resize did not produce frames")
            dx, dy = self.args.width - value["viewport_width"], self.args.height - value["viewport_height"]
            if dx == 0 and dy == 0:
                print(json.dumps({"viewport": [self.args.width, self.args.height], "client": [width, height], "resize_attempts": attempt + 1}), flush=True)
                return
            width += round(dx / .9) if abs(dx) > 1 else dx
            height += round(dy / .9) if abs(dy) > 1 else dy
            if not (500 <= width <= 2550 and 400 <= height <= 1500):
                raise RuntimeError("Requested viewport does not fit the desktop/layout")
        raise RuntimeError("Could not fit exact validation viewport")

    def wait(self, frames):
        start = self.stats()
        target = start["gpu_frame_number"] + frames
        deadline = time.monotonic() + 90
        while time.monotonic() < deadline:
            value = self.stats()
            if value["gpu_frame_number"] >= target and value.get("textures_tracked_residency_complete"):
                return value
            time.sleep(.01)
        raise TimeoutError("Warm-up did not complete")

    def capture(self, label, view):
        self.camera()
        path = "save/screenshots/validation/gi5-validation-" + label + "-" + view + ".png"
        arguments = {"path": path, "view": view}
        if self.args.capture_size:
            arguments["max_dimension"] = self.args.capture_size
        result = self.command("render.screenshot", arguments)
        if not result.get("success"):
            raise RuntimeError(str(result))
        self.camera()
        return path

    def sample(self):
        self.setup()
        for repeat in range(1, self.args.repeats + 1):
            self.wait(120)
            before = self.camera()
            records, previous, stable = [], -1, None
            started = time.monotonic()
            while len(records) < self.args.samples:
                if time.monotonic() - started > 120:
                    raise TimeoutError("Distinct GPU frame window timed out")
                value = self.stats()
                frame = value.get("gpu_frame_number", -1)
                if frame <= previous or value.get("graph.gpu_coverage") != "complete":
                    continue
                if not value.get("textures_tracked_residency_complete") or not value.get("temporal_aa_effective"):
                    raise RuntimeError("Cold residency or wrong TAA mode")
                if not value.get("ray_query_shadows_active"):
                    raise RuntimeError("Expected query shadows")
                world = self.args.mode not in ("screen", "off")
                if world and (value.get(PREFIX + "world_trace.metric.world_active") != 1 or value.get(PREFIX + "world_trace.metric.world_initialized") != 12288 or value.get(PREFIX + "world_trace.metric.world_dirty") != 0):
                    raise RuntimeError("World field is not settled")
                if self.args.mode != "off" and value.get(PREFIX + "temporal.metric.history_valid") != 1:
                    raise RuntimeError("GI history invalid")
                state = (value["graph.definition_hash"], value["textures_resident_bytes"], value.get(PREFIX + "world_trace.metric.world_reset_count"))
                stable = stable or state
                if state != stable:
                    raise RuntimeError("Definition, scene epoch or residency changed")
                previous = frame
                value["validation.groups"] = groups(value)
                records.append(value)
            after = self.camera()
            metrics = {}
            for key, value in records[0].items():
                if isinstance(value, (int, float)) and not isinstance(value, bool) and (key.endswith("_ms") or key.endswith("_bytes") or key.endswith(".world_payload") or key.endswith(".area_payload")):
                    values = [r[key] for r in records]
                    if all(isinstance(v, (int, float)) and math.isfinite(v) for v in values):
                        metrics[key] = {"p50": percentile(values, .5), "p95": percentile(values, .95)}
            grouped = {key: {"p50": percentile([r["validation.groups"][key] for r in records], .5), "p95": percentile([r["validation.groups"][key] for r in records], .95)} for key in groups(records[0])}
            report = {"head": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(), "configuration": "RelWithDebInfo", "api": "vulkan", "validation": "normal optimized configuration", "fixture": self.args.fixture, "mode": self.args.mode, "pid": self.args.pid, "viewport": [self.args.width, self.args.height], "path_tracing": False, "query_shadows": True, "taa": True, "warmup_frames": 120, "count": len(records), "elapsed_seconds": time.monotonic() - started, "camera_before": before, "camera_after": after, "metrics": metrics, "groups": grouped, "samples": records}
            label = f"{self.args.fixture}-{self.args.mode}-{repeat}"
            write(ROOT / "build" / ("gi5-validation-" + label + ".json"), report)
            print(json.dumps({"label": label, "gpu": metrics.get("total_gpu_ms"), "cpu_record": metrics.get("cpu_record_ms"), "groups": grouped}), flush=True)

    def snapshots(self):
        self.setup()
        value = self.wait(160)
        before = self.camera()
        paths = []
        for index in range(self.args.samples):
            for view in self.args.views.split(","):
                paths.append(self.capture(self.args.fixture + "-" + self.args.mode + "-" + str(index), view))
            self.wait(3)
        write(ROOT / "build" / f"gi5-validation-{self.args.fixture}-{self.args.mode}-snapshots.json", {"camera": before, "stats": value, "paths": paths})
        print(json.dumps({"captures": len(paths), "viewport": [value["viewport_width"], value["viewport_height"]]}))

    def sweep(self):
        if self.args.fixture != "cornell":
            raise ValueError("The area-shadow sweep uses the Cornell camera/light fixture")
        self.setup()
        self.wait(160)
        stages = [
            ("camera-small", 1, (.1, 2.65, 5.5), (0., -90., 0.)),
            ("camera-turn", 1, (.3, 2.65, 5.5), (0., -86., 0.)),
            ("camera-cut", 1, (1.5, 2.65, 5.5), (0., -75., 0.)),
            ("camera-restored", *POSES["cornell"]),
            ("light-shift", 2, (.4, 5.315, -3.042968), (0., 0., 0.)),
            ("light-away", 2, (-.234011, 1000., -3.042968), (0., 0., 0.)),
            ("light-restored", 2, (-.234011, 5.315, -3.042968), (0., 0., 0.)),
        ]
        records = []
        try:
            for label, actor, position, rotation in stages:
                before = self.stats()
                self.set_pose(actor, position, rotation)
                early = self.wait(2)
                paths = [self.capture(f"cornell-{self.args.mode}-{label}-early", view) for view in self.args.views.split(",")]
                settled = self.wait(120)
                paths += [self.capture(f"cornell-{self.args.mode}-{label}-settled", view) for view in self.args.views.split(",")]
                records.append({"stage": label, "before": before, "early": early, "settled": settled, "paths": paths})
                print(json.dumps({"stage": label, "world_resets": settled.get(PREFIX + "world_trace.metric.world_reset_count"), "shadow_resets": settled.get(PREFIX + "area_trace.metric.area_history_resets"), "dirty_early": early.get(PREFIX + "world_trace.metric.world_dirty")}), flush=True)
        finally:
            self.set_pose(*POSES["cornell"])
            self.set_pose(2, (-.234011, 5.315, -3.042968), (0., 0., 0.))
        write(ROOT / "build" / f"gi5-validation-cornell-{self.args.mode}-sweep.json", records)

    def isolation(self):
        if self.args.fixture != "thinwall":
            raise ValueError("Isolation requires the authored two-room fixture")
        self.setup()
        self.wait(200)
        records = []

        def capture_stage(label, warm):
            value = self.wait(warm)
            paths = [self.capture("thinwall-" + label, view) for view in ("scene_color", "diffuse_source", "diffuse_irradiance", "world_coverage")]
            records.append({"stage": label, "stats": value, "paths": paths})

        try:
            capture_stage("closed-dark", 120)
            self.set_pose(8, (-1.5, 1.5, .5), (-10., -90., 0.))
            capture_stage("closed-lit", 120)
            self.set_pose(*POSES["thinwall"])
            self.set_pose(6, (-1000., 1.5, -1.), (0., 0., 90.))
            self.set_pose(7, (1000., 1.5, -1.), (0., 0., -90.))
            capture_stage("open-early", 2)
            capture_stage("open-settled", 160)
            self.set_pose(6, (-.025, 1.5, -1.), (0., 0., 90.))
            self.set_pose(7, (.025, 1.5, -1.), (0., 0., -90.))
            capture_stage("closed-again-early", 2)
            capture_stage("closed-again-settled", 160)
        finally:
            self.set_pose(6, (-.025, 1.5, -1.), (0., 0., 90.))
            self.set_pose(7, (.025, 1.5, -1.), (0., 0., -90.))
            self.set_pose(*POSES["thinwall"])
        write(ROOT / "build/gi5-validation-thinwall-isolation.json", records)
        print(json.dumps({"stages": len(records)}))

    def response(self):
        if self.args.fixture != "offscreen":
            raise ValueError("Response uses the authored off-screen light fixture")
        self.setup()
        self.wait(160)
        paths = []
        records = []
        try:
            paths.append(self.capture(f"response-{self.args.mode}-lit-reference", "diffuse_irradiance"))
            self.set_pose(7, (0., 1000., 5.5), (0., 0., 0.))
            self.wait(160)
            paths.append(self.capture(f"response-{self.args.mode}-dark-reference", "diffuse_irradiance"))
            self.set_pose(7, (0., 2.6, 5.5), (0., 0., 0.))
            start = time.monotonic()
            first = self.stats()
            origin = first["frame_number"]
            for offset in (1, 4, 8, 16, 24, 32, 48, 72, 120):
                deadline = time.monotonic() + 45
                while True:
                    value = self.stats()
                    if value["gpu_frame_number"] >= origin + offset:
                        break
                    if time.monotonic() > deadline:
                        raise TimeoutError("Response frames did not advance")
                    time.sleep(.005)
                before = time.monotonic() - start
                path = self.capture(f"response-{self.args.mode}-{offset}", "diffuse_irradiance")
                after = self.stats()
                records.append({"target_offset": offset, "elapsed_before_capture": before, "elapsed_after_capture": time.monotonic() - start, "submitted_frame_origin": origin, "before": value, "after": after, "path": path})
            self.wait(160)
            paths.append(self.capture(f"response-{self.args.mode}-final-reference", "diffuse_irradiance"))
            retained = self.stats()
            self.set_pose(6, (.3, 1.7, 5.), (-10., -85., 0.))
            self.wait(8)
            moved = self.stats()
            self.set_pose(4, (.5, .8, -1.), (0., 0., 0.))
            dirty = self.wait(2)
            self.wait(120)
            self.set_pose(6, (100., 1.7, 5.), (-10., -90., 0.))
            self.wait(8)
            outside = self.stats()
            self.capture(f"outside-volume-{self.args.mode}", "world_coverage")
        finally:
            self.set_pose(*POSES["offscreen"])
            self.set_pose(4, (0., .8, -1.), (0., 0., 0.))
            self.set_pose(7, (0., 2.6, 5.5), (0., 0., 0.))
        write(ROOT / "build" / f"gi5-validation-response-{self.args.mode}.json", {"paths": paths, "records": records, "camera_before": retained, "camera_after": moved, "occluder_dirty": dirty, "outside": outside})
        print(json.dumps({"response_captures": len(records), "world_reset_camera_before": retained.get(PREFIX + "world_trace.metric.world_reset_count"), "world_reset_camera_after": moved.get(PREFIX + "world_trace.metric.world_reset_count"), "occluder_dirty": dirty.get(PREFIX + "world_trace.metric.world_dirty")}))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("operation", choices=("prepare", "sample", "snapshots", "sweep", "isolation", "response"))
    parser.add_argument("--pid", type=int)
    parser.add_argument("--port", type=int, default=37489)
    parser.add_argument("--fixture", choices=POSES, default="cornell")
    parser.add_argument("--mode", default="world")
    parser.add_argument("--width", type=int, default=1920)
    parser.add_argument("--height", type=int, default=1080)
    parser.add_argument("--samples", type=int, default=120)
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--views", default="scene_color,diffuse_source,area_shadow_visibility")
    parser.add_argument("--capture-size", type=int, default=0)
    args = parser.parse_args()
    if args.operation == "prepare":
        prepare()
        return
    if not args.pid:
        parser.error("--pid is required")
    session = Session(args)
    try:
        session.fit_extent()
        getattr(session, args.operation)()
    finally:
        session.client.close()


if __name__ == "__main__":
    main()
