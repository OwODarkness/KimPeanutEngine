"""Bounded visible TAA on/off replay; launch the conveyor level through MCP first.

Timed replay is not exposed by MCP. Disconnect MCP, run this local JSON-lines
client, then reconnect. No renderer code/settings are persisted by this tool.
"""

from __future__ import annotations

import argparse
import ctypes
from ctypes import wintypes
import importlib.util
import json
import math
from pathlib import Path
import shutil
import socket
import subprocess
import time

ROOT = Path(__file__).resolve().parents[3]


def module(name, relative):
    spec = importlib.util.spec_from_file_location(name, ROOT / relative)
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pid", required=True, type=int)
    parser.add_argument("--port", default=37373, type=int)
    parser.add_argument("--record", action="store_true")
    parser.add_argument("--compare", action="store_true", help="Replay on/off/on instead of TAA-on only")
    parser.add_argument("--seconds", default=6.0, type=float, help="Seconds per segment (0.5 to 6)")
    parser.add_argument("--motion-cycles", type=int, choices=range(1, 9), default=1)
    args = parser.parse_args()
    if not .5 <= args.seconds <= 6:
        parser.error("--seconds must be between 0.5 and 6")
    replay = module("r6_replay", "tools/validation/r6/runtime_replay.py")
    windows = module("cg0_windows", "tools/validation/cluster_geometry/cg0_runtime.py")
    user, handle = windows.window(args.pid)
    if user.GetForegroundWindow() != handle:
        raise RuntimeError("Conveyor GLFW30 window must be foreground on Default")
    fixture = json.loads(Path(__file__).with_name("conveyor_fixture.json").read_text())
    client = replay.RuntimeClient("127.0.0.1", args.port, buffering=65536)
    client.socket.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    output = ROOT / "save/diagnostics/conveyor-motion"
    if args.motion_cycles != 1:
        output = output / f"cycles-{args.motion_cycles}-{time.time_ns()}"
    output.mkdir(parents=True, exist_ok=True)
    report = {"fixture": fixture, "desktop": "Default", "motion_cycles": args.motion_cycles, "segments": []}
    recorder = None
    camera = None
    original_taa = True
    modes = (True, False, True) if args.compare else (True,)

    def command(name, values=None):
        result = client.request({"op": "execute", "command": name, "arguments": values or {}})
        deadline = time.monotonic() + 30
        while result.get("status") == "pending":
            if time.monotonic() >= deadline:
                raise TimeoutError(name)
            time.sleep(.001)
            result = client.request({"op": "poll", "request_id": result["request_id"]})
        if result.get("status") != "success":
            raise RuntimeError(f"{name}: {result}")
        return result["data"]

    def pose(x):
        position, rotation = fixture["camera_position"], fixture["camera_rotation"]
        command("actor.transform.set", {
            "id": camera["id"], "generation": camera["generation"],
            "local_position_x": float(position[0] + x) + 1e-8,
            "local_position_y": float(position[1]) + 1e-8,
            "local_position_z": float(position[2]) + 1e-8,
            "local_pitch": float(rotation[0]) + 1e-8,
            "local_yaw": float(rotation[1]) + 1e-8,
            "local_roll": float(rotation[2]) + 1e-8})

    try:
        actors = replay.flatten_actor_page(command("actor.list", {
            "offset": 0, "limit": 8, "name_contains": fixture["camera_actor"]}))
        if len(actors) != 1 or actors[0]["name"] != fixture["camera_actor"]:
            raise RuntimeError("Expected the conveyor baseline camera")
        camera = actors[0]
        initial = command("stats", {"json": True})
        original_taa = initial["temporal_aa_requested"]
        if initial["path_trace_active"] or initial.get(
                "pass.raster/lighting/compose.metric.gi_effective_mode") != 3:
            raise RuntimeError("Expected current GI5 mode 3 with PT off")
        report["initial"] = initial
        if args.record:
            ffmpeg = shutil.which("ffmpeg")
            if not ffmpeg:
                raise RuntimeError("ffmpeg is required for --record")
            rect = wintypes.RECT()
            user.GetWindowRect(handle, ctypes.byref(rect))
            width, height = rect.right - rect.left, rect.bottom - rect.top
            # Capture only this visible window's bounds, including its UI.
            recorder = subprocess.Popen([
                ffmpeg, "-hide_banner", "-loglevel", "error", "-nostdin", "-y",
                "-f", "gdigrab", "-framerate", "30", "-draw_mouse", "0",
                "-offset_x", str(rect.left), "-offset_y", str(rect.top),
                "-video_size", f"{width}x{height}", "-i", "desktop", "-t",
                str(len(modes) * (args.seconds + 3.5) + 1),
                "-vf", "pad=ceil(iw/2)*2:ceil(ih/2)*2", "-c:v", "libx264",
                "-preset", "veryfast", "-crf", "0", "-pix_fmt", "yuv444p",
                str(output / ("taa-on-off-motion.mp4" if args.compare else "taa-on-motion-baseline.mp4"))],
                stdin=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)
        for enabled in modes:
            command("render.temporal_aa.configure", {"enabled": enabled, "history_weight": .9})
            pose(0)
            time.sleep(1.5)
            before = command("stats", {"json": True})
            started, updates, path = time.monotonic(), 0, []
            while (elapsed := time.monotonic() - started) < args.seconds:
                if user.GetForegroundWindow() != handle:
                    raise RuntimeError("Replay interrupted: engine lost foreground")
                offset = .8 * math.sin(2 * math.pi * args.motion_cycles * elapsed / args.seconds)
                pose(offset)
                path.append({"seconds": elapsed, "offset_x": offset})
                updates += 1
            moving = command("stats", {"json": True})
            pose(0)
            motion_seconds = time.monotonic() - started
            time.sleep(2)
            report["segments"].append({"taa": enabled, "seconds": motion_seconds,
                                       "camera_updates": updates, "before": before,
                                       "moving": moving, "path": path,
                                       "after": command("stats", {"json": True})})
            print(json.dumps({"taa": enabled, "camera_updates": updates}), flush=True)
    finally:
        try:
            if camera:
                pose(0)
            command("render.temporal_aa.configure", {"enabled": original_taa, "history_weight": .9})
        finally:
            client.close()
            if recorder:
                recorder.wait(timeout=30)
                report["recording_exit_code"] = recorder.returncode
            (output / "report.json").write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main()
