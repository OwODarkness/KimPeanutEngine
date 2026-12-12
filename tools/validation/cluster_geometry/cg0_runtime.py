"""Bounded CG0 replay/sampling on an MCP-launched runtime; never launches it.

The native command catalog has no timed replay/bulk sample operation. After MCP
readiness/configuration, disconnect MCP and use the existing JSON-lines client
for bounded completed-frame sampling. Reconnect MCP for normal inspection.
"""

from __future__ import annotations

import argparse
import ctypes
from ctypes import wintypes
import importlib.util
import json
import math
from pathlib import Path
import socket
import statistics
import subprocess
import time

ROOT = Path(__file__).resolve().parents[3]
HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("r6_replay", ROOT / "tools/validation/r6/runtime_replay.py")
replay = importlib.util.module_from_spec(spec)
spec.loader.exec_module(replay)


def write(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def window(pid, *, background=False):
    user = ctypes.WinDLL("user32", use_last_error=True)
    user.SetProcessDPIAware()
    user.GetThreadDesktop.argtypes = [wintypes.DWORD]
    user.GetThreadDesktop.restype = wintypes.HANDLE
    user.GetForegroundWindow.restype = wintypes.HWND
    user.GetUserObjectInformationW.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p,
                                             wintypes.DWORD, ctypes.POINTER(wintypes.DWORD)]
    handles = []
    callback = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)

    def visit(handle, unused):
        actual = wintypes.DWORD()
        tid = user.GetWindowThreadProcessId(handle, ctypes.byref(actual))
        name = ctypes.create_unicode_buffer(64)
        user.GetClassNameW(handle, name, 64)
        if actual.value == pid and name.value == "GLFW30":
            desktop = ctypes.create_unicode_buffer(256)
            needed = wintypes.DWORD()
            ok = user.GetUserObjectInformationW(user.GetThreadDesktop(tid), 2, desktop,
                                                ctypes.sizeof(desktop), ctypes.byref(needed))
            if ok and desktop.value == "Default":
                handles.append(handle)
        return True

    user.EnumWindows(callback(visit), 0)
    if len(handles) != 1:
        raise RuntimeError("Expected exactly one PID-owned GLFW30 window on Default")
    handle = handles[0]
    if background:
        # Keep rendering on Default without taking keyboard focus.
        user.SetWindowPos.argtypes = [wintypes.HWND, wintypes.HWND, ctypes.c_int, ctypes.c_int,
                                      ctypes.c_int, ctypes.c_int, wintypes.UINT]
        hwnd_bottom = 1
        no_size_move_activate = 0x0001 | 0x0002 | 0x0010
        if not user.SetWindowPos(handle, hwnd_bottom, 0, 0, 0, 0, no_size_move_activate):
            raise ctypes.WinError(ctypes.get_last_error())
        return user, handle
    if user.IsIconic(handle):
        user.ShowWindow(handle, 9)
    user.SetForegroundWindow(handle)
    if user.GetForegroundWindow() != handle:
        current_thread = ctypes.windll.kernel32.GetCurrentThreadId()
        foreground = user.GetForegroundWindow()
        foreground_thread = user.GetWindowThreadProcessId(foreground, None)
        attached = user.AttachThreadInput(current_thread, foreground_thread, True)
        try:
            user.BringWindowToTop(handle)
            user.SetForegroundWindow(handle)
        finally:
            if attached:
                user.AttachThreadInput(current_thread, foreground_thread, False)
    return user, handle


class Session:
    def __init__(self, args):
        self.args = args
        self.manifest = json.loads((HERE / "cg0_fixtures.json").read_text())
        self.fixture = self.manifest["fixtures"][args.fixture]
        self.user, self.handle = window(args.pid)
        self.client = replay.RuntimeClient("127.0.0.1", args.port, buffering=65536)
        self.client.socket.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        actors = replay.flatten_actor_page(self.command("actor.list", {
            "name_contains": self.fixture["camera_name"], "limit": 8}))
        actors = [a for a in actors if a["name"] == self.fixture["camera_name"]]
        if len(actors) != 1:
            raise RuntimeError("Expected fixture camera; wrong loaded level")
        self.actor = actors[0]
        self.identity = {"head": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(),
                         "working_tree": subprocess.check_output(["git", "status", "--short"], cwd=ROOT, text=True),
                         "configuration": args.configuration, "api": args.api,
                         "validation": "enabled" if args.configuration == "Debug" and args.api == "vulkan" else "normal configuration",
                         "pid": args.pid, "desktop": "Default",
                         "foreground_verified": self.user.GetForegroundWindow() == self.handle,
                         "fixture": args.fixture, "level": self.fixture["level"],
                         "manifest": self.fixture, "viewport": self.manifest["viewport"],
                         "transport": "JSON-lines fallback: native timed replay/bulk sample operation not exposed by MCP"}

    def command(self, name, arguments=None):
        return self.client.command(name, arguments or {})["data"]

    def stats(self, strict=True):
        value = self.command("stats", {"json": True})
        if self.user.IsIconic(self.handle) or not self.user.IsWindowVisible(self.handle):
            raise RuntimeError("Runtime was minimized/hidden")
        if value.get("path_trace_active") or value.get("ray_query_shadows_active"):
            raise RuntimeError("Geometry baseline requires PT/query shadows off")
        if value.get("last_required_graph_failure.valid"):
            raise RuntimeError("Required graph failure")
        if strict and [value.get("viewport_width"), value.get("viewport_height")] != self.manifest["viewport"]:
            raise RuntimeError("Render viewport changed")
        return value

    def setup(self):
        self.command("render.temporal_aa.configure", {"enabled": False, "history_weight": .9})
        self.command("render.screen_space_ao.configure", {"enabled": False, "radius": .5,
                      "bias": .02, "strength": 1., "quality": "medium"})
        self.command("render.height_fog.configure", {"enabled": False, "affect_sky": False,
                      "density": 0., "reference_height": 0., "height_falloff": .1,
                      "max_distance": 100., "red": .5, "green": .5, "blue": .5})
        self.workspace = self.command("editor.workspace.query")
        for key, fraction in [("right_column", .94), ("left_column", .07), ("tool_row", .90)]:
            self.command("editor.workspace.split.set", {"id": key, "fraction": fraction})
        width, height = 2400, 1400
        for attempt in range(12):
            self.command("window.resize", {"width": width, "height": height})
            time.sleep(.25)
            first = self.stats(False)
            self.wait(8, strict=False)
            value = self.stats(False)
            dx = 1920 - value["viewport_width"]
            dy = 1080 - value["viewport_height"]
            if dx == 0 and dy == 0:
                self.identity["client"] = [width, height]
                return
            width += round(dx / .85) if abs(dx) > 2 else dx
            height += round(dy / .90) if abs(dy) > 2 else dy
            if not (1000 <= width <= 2560 and 800 <= height <= 1500):
                raise RuntimeError(f"Could not fit 1080p in viewport layout: {width}x{height}, last {first}")
        raise RuntimeError("Exact 1080p fitting did not converge")

    def pose(self, frame):
        self.command("actor.transform.set", {
            "id": self.actor["id"], "generation": self.actor["generation"],
            **dict(zip(["local_position_x", "local_position_y", "local_position_z"], map(float, frame["position"]))),
            **dict(zip(["local_pitch", "local_yaw", "local_roll"], map(float, frame["rotation_degrees"])))})

    def camera(self):
        return self.command("actor.query", {"id": self.actor["id"], "generation": self.actor["generation"]})

    def wait(self, frames, strict=True):
        initial = self.stats(strict)
        target = initial["gpu_frame_number"] + frames
        deadline = time.monotonic() + 90
        while time.monotonic() < deadline:
            value = self.stats(strict)
            if value["gpu_frame_number"] >= target and value.get("textures_tracked_residency_complete"):
                return value
            time.sleep(.02)
        raise TimeoutError("Completed-frame warm-up timed out")

    def capture(self, label, views=("scene_color", "base_color", "world_normal", "linear_depth")):
        paths = []
        before = self.camera()
        for view in views:
            path = f"save/screenshots/validation/cg0-{self.args.api}-{self.args.fixture}-{label}-{view}.png"
            result = self.command("render.screenshot", {"path": path, "view": view})
            if not result.get("success"):
                raise RuntimeError(str(result))
            paths.append(path)
        if before != self.camera():
            raise RuntimeError("Camera changed during captures; reject the image pair")
        return paths

    def sample(self, pair, pose_name):
        frame = self.fixture["camera_path"][0 if pose_name == "near" else 2]
        if pose_name == "far":
            start = self.fixture["camera_path"][0]
            close = self.fixture["camera_path"][2]
            frame = dict(start, position=[2 * a - b for a, b in zip(start["position"], close["position"])])
        self.pose(frame)
        self.wait(120)
        before = self.camera()
        values = []
        previous = -1
        stable = None
        focus_recoveries = 0
        foreground_owner = self.user.GetForegroundWindow()
        camera_position = frame["position"]
        deadline = time.monotonic() + 180
        while len(values) < 300:
            value = self.stats()
            if time.monotonic() > deadline:
                raise TimeoutError("300 distinct completed-frame sample timed out")
            if value["gpu_frame_number"] <= previous or value.get("graph.gpu_coverage") != "complete":
                time.sleep(.005)
                continue
            if value.get("temporal_aa_effective") or value.get("height_fog_effective"):
                raise RuntimeError("Unexpected temporal/fog mode")
            if self.user.GetForegroundWindow() != foreground_owner:
                focus_recoveries += 1
                if focus_recoveries > 8:
                    raise RuntimeError("Foreground owner could not remain stable for a bounded sample")
                self.wait(120)
                foreground_owner = self.user.GetForegroundWindow()
                values.clear()
                stable = None
                continue
            if any(abs(value.get("path_trace_camera_" + axis, math.inf) - expected) > 1e-4
                   for axis, expected in zip("xyz", camera_position)):
                raise RuntimeError("Active render camera differs from the fixture")
            identity = (value["graph.definition_hash"], value["textures_resident_bytes"], value["triangles"])
            stable = stable or identity
            if identity != stable or not value.get("textures_tracked_residency_complete"):
                raise RuntimeError("Scene/graph/residency changed during sample")
            previous = value["gpu_frame_number"]
            value["cg0.prepare_record_ms"] = value["cpu_scene_prepare_ms"] + value["cpu_record_ms"]
            value["cg0.foreground"] = self.user.GetForegroundWindow() == self.handle
            values.append(value)
        if before != self.camera():
            raise RuntimeError("Camera changed during sample")
        keys = ["total_gpu_ms", "frame_total_ms", "cpu_record_ms", "cpu_scene_prepare_ms", "cg0.prepare_record_ms",
                "pass.raster/geometry/g_buffer.gpu_ms", "gpu_local_memory_usage_bytes", "triangles", "draw_calls",
                "pass.raster/geometry/g_buffer.metric.instance_batches", "pass.raster/geometry/g_buffer.metric.instanced_objects"]
        metrics = {}
        for key in keys:
            series = [v.get(key) for v in values]
            if all(isinstance(v, (int, float)) and math.isfinite(v) for v in series):
                metrics[key] = {"p50": statistics.median(series),
                                "p95": statistics.quantiles(series, n=100, method="inclusive")[94]}
        result = {"identity": self.identity, "pair": pair, "pose": pose_name, "camera": before,
                  "warmup_completed_frames": 120, "distinct_samples": len(values), "metrics": metrics,
                  "focus_recoveries": focus_recoveries,
                  "foreground_owner_handle": foreground_owner,
                  "foreground_samples": sum(v["cg0.foreground"] for v in values), "samples": values}
        output = ROOT / f"save/validation/cluster_geometry/cg0/{self.args.fixture}-{pair}-{pose_name}.json"
        write(output, result)
        print(json.dumps({"output": str(output), "metrics": metrics}), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("operation", choices=["snapshot", "sample", "motion"])
    parser.add_argument("--fixture", choices=["dense", "isolated", "many", "analytic"], required=True)
    parser.add_argument("--pid", type=int, required=True)
    parser.add_argument("--port", type=int, default=37373)
    parser.add_argument("--api", choices=["vulkan", "opengl"], default="vulkan")
    parser.add_argument("--configuration", choices=["Debug", "RelWithDebInfo"], required=True)
    parser.add_argument("--start-pair", type=int, default=1)
    parser.add_argument("--pairs", type=int, default=3)
    args = parser.parse_args()
    if args.operation == "sample" and (args.configuration != "RelWithDebInfo" or args.api != "vulkan"):
        raise ValueError("Performance samples require the selected optimized Vulkan baseline")
    session = Session(args)
    try:
        session.setup()
        session.pose(session.fixture["camera_path"][0])
        session.wait(120)
        if args.operation == "sample":
            for pair in range(args.start_pair, args.start_pair + args.pairs):
                for name in ("near", "far"):
                    session.sample(pair, name)
            session.pose(session.fixture["camera_path"][0])
        elif args.operation == "motion":
            start = session.stats()["gpu_frame_number"]
            observed = []
            for frame in session.fixture["camera_path"]:
                while session.stats()["gpu_frame_number"] < start + frame["completed_frame_offset"]:
                    time.sleep(.01)
                applied_at = session.stats()["gpu_frame_number"]
                session.pose(frame)
                session.wait(8)
                observed.append({"requested": frame, "applied_after_gpu_frame": applied_at,
                                 "camera": session.camera(), "captures": session.capture(frame["label"], ("scene_color",))})
            write(ROOT / f"save/validation/cluster_geometry/cg0/{args.api}-{args.fixture}-motion.json",
                  {"identity": session.identity, "observations": observed})
        else:
            captures = session.capture("baseline")
            session.wait(120)
            captures += session.capture("repeat", ("scene_color", "base_color"))
            write(ROOT / f"save/validation/cluster_geometry/cg0/{args.api}-{args.fixture}-snapshot.json",
                  {"identity": session.identity, "stats": session.stats(), "camera": session.camera(), "captures": captures})
            print(json.dumps({"captures": captures}), flush=True)
    finally:
        session.client.close()


if __name__ == "__main__":
    main()
