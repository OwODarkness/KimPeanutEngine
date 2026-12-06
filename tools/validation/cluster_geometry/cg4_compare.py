"""Sample an MCP-launched Animals runtime; never launch or build the engine.

MCP has no bounded bulk sampling operation. Disconnect it only for this loop,
then reconnect for normal inspection and captures. Run outside the sandbox.
"""

import argparse
import importlib.util
import json
import math
from pathlib import Path
import socket
import statistics
import subprocess
import time

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
spec = importlib.util.spec_from_file_location("cg0", HERE / "cg0_runtime.py")
cg0 = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cg0)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pid", type=int, required=True)
    parser.add_argument("--port", type=int, default=37373)
    parser.add_argument("--configuration", choices=["RelWithDebInfo"], required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--traditional-lod", action="store_true",
                        help="Sample the conventional, pre-simplified Animals fixture only")
    args = parser.parse_args()
    output = (ROOT / args.output).resolve()
    if (ROOT / "save") not in output.parents:
        raise ValueError("Output must be under save/")
    user, handle = cg0.window(args.pid)
    if user.GetForegroundWindow() != handle:
        raise RuntimeError("Animals GLFW30 window is not foreground on Default")
    client = cg0.replay.RuntimeClient("127.0.0.1", args.port, buffering=65536)
    client.socket.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)

    def command(name, arguments=None):
        return client.command(name, arguments or {})["data"]

    def stats():
        value = command("stats", {"json": True})
        if user.IsIconic(handle) or user.GetForegroundWindow() != handle:
            raise RuntimeError("Window visibility/focus changed during comparison")
        if [value["viewport_width"], value["viewport_height"]] != [1920, 1080]:
            raise RuntimeError("Comparison requires a 1920x1080 scene viewport")
        if value.get("path_trace_active") or value.get("ray_query_shadows_active"):
            raise RuntimeError("PT/query shadows must be disabled")
        if any(value.get(k) for k in ["temporal_aa_effective", "screen_space_ao_effective", "height_fog_effective"]):
            raise RuntimeError("Comparison requires the configured raster baseline")
        if value.get("last_required_graph_failure.valid") or not value.get("textures_tracked_residency_complete"):
            raise RuntimeError("Graph or texture residency is not ready")
        return value

    def wait_frames(count):
        target = stats()["gpu_frame_number"] + count
        deadline = time.monotonic() + 90
        while time.monotonic() < deadline:
            value = stats()
            if value["gpu_frame_number"] >= target:
                return
            time.sleep(.005)
        raise TimeoutError("Completed-frame warm-up timed out")

    identity = {
        "commit": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(),
        "working_tree": subprocess.check_output(["git", "status", "--short"], cwd=ROOT, text=True),
        "configuration": args.configuration, "api": "vulkan", "pid": args.pid,
        "level": "level/cg4_animals_traditional_lod.level" if args.traditional_lod else "level/cg3_animals.level",
        "viewport": [1920, 1080],
        "desktop": "Default", "foreground_verified": True,
        "transport": "Bounded JSON-lines sampling: MCP has no bulk sampling operation",
        "warmup_completed_frames": 120, "distinct_samples_per_mode": 300,
    }
    rows = []
    try:
        camera = tuple(stats()["path_trace_camera_" + a] for a in "xyz")
        actors = cg0.replay.flatten_actor_page(command("actor.list", {"name_contains": "Animals Overview Camera", "limit": 8}))
        if len(actors) != 1:
            raise RuntimeError("Expected one Animals overview camera")
        actor = actors[0]
        actor_key = {"id": actor["id"], "generation": actor["generation"]}
        identity["camera_actor"] = command("actor.query", actor_key)
        modes = [("source", "source", False, 1.000001),
                 ("gpu_full", "gpu", True, 1.000001),
                 ("gpu_1px", "gpu", False, 1.000001),
                 ("gpu_4px", "gpu", False, 4.000001),
                 ("source_repeat", "source", False, 1.000001)]
        if args.traditional_lod:
            expected = json.loads((HERE / "traditional_lod_fixture.json").read_text())["instantiated_triangles"]
            if stats()["triangles"] != expected:
                raise RuntimeError("Wrong traditional LOD fixture triangle count")
            modes = [("traditional_lod", "source", False, 1.000001)]
        for label, mode, full, threshold in modes:
            command("render.geometry.cluster", {"mode": mode, "full_detail": full,
                    "threshold": threshold, "culling": True, "compare": False,
                    "queue_limit": 4294967295, "command_limit": 4294967295, "fail_reset": False})
            wait_frames(120)
            status = command("render.geometry.cluster")
            if mode == "gpu" and (not status["gpu_ready"] or not status["gpu_instances"]):
                raise RuntimeError("GPU comparison silently fell back")
            camera_before = command("actor.query", actor_key)
            if camera_before != identity["camera_actor"]:
                raise RuntimeError("Camera changed between comparison modes")
            values, previous, stable = [], -1, None
            deadline = time.monotonic() + 120
            while len(values) < 300:
                v = stats()
                if time.monotonic() > deadline:
                    raise TimeoutError("300 distinct samples timed out")
                if v["gpu_frame_number"] <= previous or v.get("graph.gpu_coverage") != "complete":
                    time.sleep(.005)
                    continue
                if tuple(v["path_trace_camera_" + a] for a in "xyz") != camera:
                    raise RuntimeError("Render camera changed")
                signature = (v["graph.definition_hash"], v["textures_resident_bytes"], v["triangles"])
                stable = stable or signature
                if signature != stable or v.get("geometry_diagnostic_view") != 0:
                    raise RuntimeError("Scene, graph, residency or view changed")
                if v.get("pass.cg4_readback.outcome") == "executed":
                    raise RuntimeError("Diagnostic readback entered normal-frame sampling")
                v["cg4.cpu_prepare_record_ms"] = v["cpu_scene_prepare_ms"] + v["cpu_record_ms"]
                v["cg4.selection_gpu_ms"] = sum(x for k, x in v.items()
                    if k.startswith("pass.cg4_") and k.endswith(".gpu_ms") and isinstance(x, (int, float)))
                previous = v["gpu_frame_number"]
                sample_fields = ["frame_total_ms", "total_gpu_ms", "cpu_record_ms", "cpu_scene_prepare_ms",
                    "cg4.cpu_prepare_record_ms", "cg4.selection_gpu_ms", "draw_calls", "gpu_frame_number",
                    "pass.raster/geometry/g_buffer.gpu_ms", "pass.raster/geometry/g_buffer.draw_calls", "pass.cg4_reset.gpu_ms",
                    "pass.cg4_finalize.gpu_ms", "gpu_local_memory_usage_bytes", "triangles"]
                values.append({key: v.get(key) for key in sample_fields})
            if command("actor.query", actor_key) != camera_before:
                raise RuntimeError("Camera orientation or transform changed during sampling")
            keys = ["frame_total_ms", "total_gpu_ms", "cpu_record_ms", "cpu_scene_prepare_ms",
                    "cg4.cpu_prepare_record_ms", "cg4.selection_gpu_ms", "draw_calls",
                    "pass.raster/geometry/g_buffer.gpu_ms", "pass.raster/geometry/g_buffer.draw_calls", "pass.cg4_reset.gpu_ms",
                    "pass.cg4_finalize.gpu_ms", "gpu_local_memory_usage_bytes"]
            metrics = {}
            for key in keys:
                series = [v.get(key) for v in values]
                if all(isinstance(v, (int, float)) and math.isfinite(v) for v in series):
                    metrics[key] = {"p50": statistics.median(series),
                                    "p95": statistics.quantiles(series, n=100, method="inclusive")[94]}
            rows.append({"mode": label, "settings": {"full_detail": full, "threshold": threshold,
                         "culling": True}, "status": status, "metrics": metrics,
                         "first_frame": values[0]["gpu_frame_number"],
                         "last_frame": values[-1]["gpu_frame_number"], "samples": values})
            cg0.write(output, {"identity": identity, "camera": camera, "runs": rows})
            print(json.dumps({"mode": label, "metrics": metrics}), flush=True)
    finally:
        client.close()


if __name__ == "__main__":
    main()
