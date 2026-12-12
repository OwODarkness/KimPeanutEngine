"""Run a candle Shader Lab session through the checkout's MCP server on Windows."""

import argparse
import asyncio
import ctypes as ct
from ctypes import wintypes as win
import hashlib
import json
import math
import os
from pathlib import Path
import re
import subprocess
import sys
import time

from mcp import ClientSession, StdioServerParameters
from mcp.client.stdio import stdio_client
from particle_motion import measure

ROOT = Path(__file__).resolve().parents[3]
PNG = Path("save/screenshots/validation")
PASS = "pass.raster/particles."
GEOMETRY = "pass.raster/geometry/g_buffer."
LIGHTING = "pass.raster/lighting."


def desktop(thread):
    user = ct.windll.user32
    user.GetThreadDesktop.restype = win.HANDLE
    name = ct.create_unicode_buffer(128)
    handle = win.HANDLE(user.GetThreadDesktop(thread))
    return (user.GetUserObjectInformationW(handle, 2, name, ct.sizeof(name), ct.byref(win.DWORD()))
            and name.value == "Default")


def window(pid):
    windows = []
    user = ct.windll.user32

    @ct.WINFUNCTYPE(win.BOOL, win.HWND, win.LPARAM)
    def visit(hwnd, _):
        owner = win.DWORD()
        thread = user.GetWindowThreadProcessId(win.HWND(hwnd), ct.byref(owner))
        if owner.value == pid:
            name = ct.create_unicode_buffer(64)
            user.GetClassNameW(win.HWND(hwnd), name, len(name))
            if name.value == "GLFW30" and desktop(thread):
                windows.append(win.HWND(hwnd))
        return True

    user.EnumWindows(visit, 0)
    return windows[0] if len(windows) == 1 else None


def summarize(rows):
    result = {}
    for metric in ("instances", "bytes", "draws", "record_ms", "gpu_ms", "geometry_gpu_ms", "geometry_draws",
                   "lighting_gpu_ms", "graph_gpu_ms", "cpu_total_ms", "game_tick_work_ms", "frame_total_ms"):
        values = sorted(row[metric] for row in rows if row[metric] is not None)
        summary = {"samples": len(values)}
        for p in (50, 95):
            summary[f"p{p}"] = values[math.ceil(p * len(values) / 100) - 1] if len(values) == len(rows) else None
        result[metric] = summary
    return result


def motion_sample(seconds, frame, metrics):
    return {"seconds": seconds, "frame": frame, "tick": metrics["candle_tick"],
            "sequence": metrics["candle_sequence"], "size": metrics["candle_size"],
            "brightness": metrics["candle_brightness"],
            "tip": [metrics["candle_tip_d" + axis] for axis in "xyz"]}


class Session:
    def __init__(self, client, args):
        self.client = client
        self.args = args
        self.profile = "candle_dungeon_particles" if args.dungeon else "particles"
        self.config = "RelWithDebInfo" if args.samples else "Debug"
        self.report = {"profile": self.profile, "configuration": self.config, "api": args.api,
                       "commit": subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip(),
                       "tree": subprocess.check_output(["git", "status", "--short"], text=True).splitlines(),
                       "captures": {}}
        exe = ROOT / "build" / self.config / "KimPeanutEngine.exe"
        self.report["binary_sha256"] = hashlib.sha256(exe.read_bytes()).hexdigest()

    async def call(self, tool, **arguments):
        reply = await self.client.call_tool(tool, arguments)
        if reply.is_error:
            raise RuntimeError(str(reply.content)[:700])
        result = reply.structured_content or json.loads(reply.content[0].text)
        if result.get("status") == "error" and not (tool == "wait_engine_ready" and result.get("ready")):
            raise RuntimeError(str(result)[:900])
        return result

    async def command(self, name, **arguments):
        reply = await self.call("execute_engine_command", command=name, arguments=arguments)
        if reply.get("status") != "success":
            raise RuntimeError(str(reply)[:700])
        return reply["data"]

    async def frame(self):
        checked = await self.call("render_capabilities", live=True, profile=self.profile)
        if checked.get("verified") is not True:
            raise RuntimeError(str(checked)[:900])
        return checked["observed"]

    async def wait_for(self, predicate, seconds=60):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            value = await predicate()
            if value:
                return value
            await asyncio.sleep(0.05)
        raise TimeoutError(predicate.__name__)

    async def actor(self, name):
        result = await self.command("actor.list", name_contains=name)
        if result["count"] != 1:
            raise ValueError(f"Expected one actor named {name}")
        return {k: result["actors.0." + k] for k in ("id", "generation")}

    async def move(self, handle, xyz, pitch=0.0, yaw=0.0):
        xyz = list(map(float, xyz))
        await self.command("actor.transform.set", **handle, local_position_x=xyz[0],
                           local_position_y=xyz[1], local_position_z=xyz[2],
                           local_pitch=pitch, local_yaw=yaw, local_roll=0.0)

    async def hold(self, handle, tick):
        request = await self.command("actor.particle.restart", **handle, hold_tick=tick)

        async def held():
            observed = await self.frame()
            p = observed["features"]["particles"]
            if p["particle_sequence"] == request["sequence"] and p["particle_tick"] == tick:
                if p["particle_instances"] != min(tick, 30) or p["particle_draws"] != int(tick > 0):
                    raise RuntimeError(str(p))
                return observed

        return await self.wait_for(held)

    async def capture(self, suffix, frame):
        path = PNG / f"{self.args.tag}-{suffix}.png"
        if path.exists():
            raise FileExistsError(path)
        await self.call("capture_screenshot", view="scene_color", path=path.as_posix())
        if not path.is_file():
            raise RuntimeError(f"Missing capture {path}")
        self.report["captures"][suffix] = {"path": path.as_posix(), "before_capture": frame}
        print(path, flush=True)

    async def check_shader(self):
        lab = (await self.command("render.lab.describe"))["lab"]
        case = next(c for c in lab["unit_cases"] if c["case_id"] == "particles.candle")
        queued = await self.command("render.lab.run", case_id=case["case_id"])

        async def terminal():
            data = await self.command("render.lab.report", experiment=queued["lab"]["experiment"])
            if data["lab"]["terminal"]:
                return data["lab"]

        result = self.report["unit"] = await self.wait_for(terminal)
        if result["state"] != "completed" or not result.get("passed") or len(result["steps"]) != case["steps"]:
            raise RuntimeError(str(result)[-900:])
        print(case["case_id"], result["api"], result["state"], flush=True)

    async def motion(self):
        samples = []
        start = time.monotonic()
        while time.monotonic() - start < 5:
            before = time.monotonic()
            frame = await self.frame()
            midpoint = (before + time.monotonic()) / 2 - start
            p = frame["features"]["particles"]
            if not samples or frame["frame"] > samples[-1]["frame"]:
                samples.append(motion_sample(midpoint, frame["frame"], p))
            await asyncio.sleep(0.018)
        self.report["motion_samples"] = samples
        self.report["motion"] = measure(samples)
        print("motion", len(samples), "submitted frames", self.report["motion"], flush=True)

    async def sample(self, name, frame):
        # Graph timings can trail the CPU. Keep both frame IDs and skip duplicate submissions.
        rows = []
        motion = []
        start = frame["frame"] + 120
        expected = frame["features"]["particles"]["particle_live"]
        end = time.monotonic() + 120
        while len(rows) < self.args.samples:
            if time.monotonic() > end:
                raise TimeoutError(f"{len(rows)} settled submissions for {name}")
            before = time.monotonic()
            d = (await self.call("stats"))["data"]
            midpoint = (before + time.monotonic()) / 2
            f = d["graph.cpu_frame"]
            if f < start or (rows and f <= rows[-1]["graph_frame"]):
                await asyncio.sleep(0.008)
                continue
            if (not d["textures_tracked_residency_complete"] or d["path_trace_active"]
                    or d["ray_query_shadows_active"] or d["last_required_graph_failure.valid"]
                    or d[PASS + "outcome"] != "executed" or d[PASS + "metric.particle_live"] != expected
                    or any(d[k] != frame[k] for k in ("viewport_width", "viewport_height"))):
                raise RuntimeError("Residency, rendering mode, viewport or particle population changed")
            if self.args.dungeon and (d[LIGHTING + "metric.admitted_lights"] != 1001
                    or d[LIGHTING + "metric.light_admission_omitted"] != 0
                    or d[LIGHTING + "metric.many_lights_active"] != 1
                    or d["pass.temporal_aa_resolve.outcome"] != "executed"):
                raise RuntimeError("Dungeon lighting or TAA changed")
            position = [d["path_trace_camera_" + k] for k in "xyz"]
            if math.dist(position, self.report["camera"]["transform"]["position"]) > 1e-4:
                raise RuntimeError(f"Camera moved to {position} at graph frame {f}")
            gpu = d[PASS + "gpu_availability"]
            if expected:
                prefix = PASS + "metric."
                metrics = {k[len(prefix):]: v for k, v in d.items() if k.startswith(prefix + "candle_")}
                motion.append(motion_sample(midpoint, f, metrics))
            rows.append({"graph_frame": f, "frame": d["frame_number"], "serial": d["graph.submission_serial"],
                         "instances": d[PASS + "metric.particle_instances"], "bytes": d[PASS + "metric.particle_bytes"],
                         "draws": d[PASS + "metric.particle_draws"], "record_ms": d[PASS + "cpu_ms"],
                         "gpu_status": gpu, "gpu_ms": d[PASS + "gpu_ms"] if gpu == "available" else None,
                         "geometry_draws": d[GEOMETRY + "draw_calls"], "geometry_gpu_ms": d[GEOMETRY + "gpu_ms"],
                         "lighting_gpu_ms": d[LIGHTING + "gpu_ms"], "cpu_total_ms": d["cpu_total_ms"],
                         "game_tick_work_ms": d["game_tick_work_ms"],
                         "graph_gpu_ms": d["total_gpu_ms"] if d["graph.gpu_coverage"] == "complete" else None,
                         "frame_total_ms": d["frame_total_ms"]})
        summary = summarize(rows)
        self.report[name] = {"start": frame, "warmup_frames": 120, "rows": rows, "summary": summary}
        if motion:
            self.report["motion"] = measure(motion)
            self.report["motion_samples"] = motion
        await self.frame()
        print(name, summary, flush=True)

    async def exercise(self):
        async def settled():
            stats = (await self.call("stats"))["data"]
            if not stats.get("textures_tracked_residency_complete"):
                return
            frame = await self.frame()
            expected = 0 if self.args.mesh else (30000 if self.args.dungeon else 30)
            if frame["features"]["particles"]["particle_live"] == expected:
                self.report["residency_bytes"] = stats["textures_resident_bytes"]
                return frame

        frame = await self.wait_for(settled)
        if not self.args.samples and not self.args.mesh:
            await self.motion()
            frame = await self.frame()
        if self.args.dungeon:
            lights = frame["features"]["clustered_lighting"]
            if lights["admitted_lights"] != 1001 or lights["light_admission_omitted"] != 0:
                raise RuntimeError(str(lights))
        if self.args.samples:
            await self.sample("live", frame)
            if self.args.dungeon:
                await self.capture("live", await self.frame())
            else:
                await self.sample("empty", await self.hold(await self.actor("wick_flame"), 0))
            return

        await self.capture("live", frame)
        if self.args.dungeon:
            await self.move(await self.actor("The vigil"), [-2.39, 1.21, 10.57], -11.0, -128.0)
            await asyncio.sleep(4)
            await self.capture("row", await self.frame())
            return
        await self.check_shader()
        handle = await self.actor("wick_flame")
        for suffix, tick in (("off", 0), ("on", 120), ("bend", 148), ("repeat", 120)):
            await self.capture(suffix, await self.hold(handle, tick))
        await self.move(handle, [0.0, 0.125, -0.125])
        await self.capture("hidden", await self.hold(handle, 60))
        await self.move(handle, self.report["emitter"]["transform"]["position"])
        await self.capture("restored", await self.hold(handle, 120))
        await self.command("window.resize", width=1100, height=800)
        await asyncio.sleep(1.5)
        await self.capture("resize", await self.frame())

    async def run(self):
        recipe = (await self.call("render_capabilities"))["profiles"][self.profile]
        self.report["recipe"] = recipe
        # Both dungeon arms keep exactly the same graph, including the idle pass on the mesh arm.
        level = "level/candle_dungeon.level" if self.args.mesh else recipe["startup_level"]
        self.report["level"] = level
        objects = json.loads((ROOT / "asset" / level).read_text())["objects"]
        self.report["camera"] = next(o for o in objects if o["kind"] == "camera")
        if not self.args.dungeon:
            self.report["emitter"] = next(o for o in objects if o["id"] == "wick_flame")
        launched = await self.call("launch_engine", mode="scene3d", render_profile=self.profile, startup_level=level,
                                   build_configuration=self.config, graphics_api=self.args.api,
                                   agent_port=self.args.port, wait_for_ready=False)
        pid = launched["process_id"]
        self.report["log"] = launched["stdout_log"]
        try:
            ready = await self.call("wait_engine_ready", ready_timeout_seconds=150, connect_timeout_seconds=40)
            self.report["verified_at_ready"] = ready.get("render_check", {}).get("verified")
            if not ready.get("ready") or not window(pid):
                raise RuntimeError("Expected one ready GLFW30 window on Default")
            print("Default GLFW30", pid, "profile at readiness", self.report["verified_at_ready"], flush=True)
            await asyncio.sleep(1.5)
            await self.exercise()
        finally:
            hwnd = window(pid)
            if hwnd:
                ct.windll.user32.PostMessageW(hwnd, 0x10, 0, 0)
                for _ in range(50):
                    await asyncio.sleep(0.2)
                    if not window(pid):
                        break
                await asyncio.sleep(1.5)
            await self.call("stop_engine")


async def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tag", required=True, help="Unique filename prefix")
    parser.add_argument("--api", choices=("vulkan", "opengl"), default="vulkan")
    parser.add_argument("--dungeon", action="store_true")
    parser.add_argument("--mesh", action="store_true", help="Use the original dungeon's static flames on the same pipeline")
    parser.add_argument("--port", type=int, default=37748)
    parser.add_argument("--samples", type=int, default=0, help="Measure RelWithDebInfo instead of capturing Debug")
    args = parser.parse_args()
    args.dungeon |= args.mesh
    if not re.fullmatch("[a-zA-Z0-9_-]+", args.tag) or not 0 <= args.samples <= 1000:
        parser.error("Choose a simple tag and 0 to 1000 samples")
    if args.dungeon and args.api != "vulkan":
        parser.error("The Many Lights dungeon requires Vulkan")
    os.chdir(ROOT)
    if sys.platform != "win32" or not desktop(ct.windll.kernel32.GetCurrentThreadId()):
        raise RuntimeError("Launch outside the sandbox on the Windows Default desktop")
    output = Path("save/validation/shader_lab") / (args.tag + ".json")
    if output.exists() or any(PNG.glob(args.tag + "-*.png")):
        raise FileExistsError("Use a new --tag to preserve prior evidence")
    output.parent.mkdir(parents=True, exist_ok=True)
    params = StdioServerParameters(command=sys.executable, args=["mcp/server.py"], env=dict(os.environ))
    async with stdio_client(params) as (reader, writer):
        async with ClientSession(reader, writer) as client:
            await client.initialize()
            session = Session(client, args)
            try:
                await session.run()
                session.report["complete"] = True
            finally:
                with output.open("x", encoding="utf-8") as stream:
                    json.dump(session.report, stream, indent=2, allow_nan=False)
                print(output)


if __name__ == "__main__":
    asyncio.run(main())
