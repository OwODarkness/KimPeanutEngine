"""Compare matched Candle Dungeon particle_session.py reports. Deltas are particles minus mesh."""

import argparse
import json
import math
from pathlib import Path
from statistics import median

PROFILE = "candle_dungeon_particles"
LEVELS = {"mesh": "level/candle_dungeon.level", "particles": f"level/{PROFILE}.level"}
METRICS = ("instances", "bytes", "draws", "record_ms", "gpu_ms", "geometry_draws", "geometry_gpu_ms",
           "lighting_gpu_ms", "graph_gpu_ms", "cpu_total_ms", "game_tick_work_ms", "frame_total_ms")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def inspect(report, arm):
    live = report["live"]
    start, rows = live["start"], live["rows"]
    require(report["complete"] is True and report["level"] == LEVELS[arm], "Incomplete or wrong level")
    require(report["profile"] == PROFILE and report["configuration"] == "RelWithDebInfo"
            and report["api"] == start["api"] == "vulkan", "Unexpected profile, build or API")
    require(report["commit"] and isinstance(report["tree"], list) and report["residency_bytes"] > 0,
            "Missing revision or residency")
    require(len(report["binary_sha256"]) == 64, "Missing executable digest")
    require(report["camera"]["id"] == "crypt_view" and report["camera"]["field_of_view_degrees"] > 0
            and all(len(report["camera"]["transform"][k]) == 3 for k in ("position", "rotation_degrees")),
            "Invalid dungeon camera")
    require(start["frame_valid"] is True and start["submission_serial"] > 0 and start["mode"] == "deferred"
            and start["viewport_width"] > 0 and start["viewport_height"] > 0
            and start["root"].endswith(f"pipeline/{PROFILE}.renderpipeline")
            and "render.particles" in start["executed_types"], "Invalid settled graph or viewport")
    features = start["features"].copy()
    particles = features.pop("particles")
    lights = features["clustered_lighting"]
    require(all(features[k]["active"] is False for k in ("path_tracing", "ray_query_shadows", "rtgi"))
            and features["taa"]["active"] and features["many_lights"]["active"]
            and lights["active"] and lights["admitted_lights"] == 1001 and lights["light_admission_omitted"] == 0,
            "Unexpected RT, TAA or lighting")
    expected = 30000 if arm == "particles" else 0
    require(particles["active"] and particles["particle_live"] == expected, "Wrong settled particle population")
    require(rows and live["warmup_frames"] >= 120 and rows[0]["graph_frame"] >= start["frame"] + live["warmup_frames"]
            and rows[0]["serial"] > start["submission_serial"], "Missing samples or warmup")
    windows = {}
    for key in ("graph_frame", "frame", "serial"):
        ids = [row[key] for row in rows]
        require(all(type(i) is int and i > 0 for i in ids) and all(a < b for a, b in zip(ids, ids[1:])),
                f"Invalid or repeated {key}")
        windows[key] = [ids[0], ids[-1]]
    for row in rows:
        require(row["gpu_status"] == "available" and row["draws"] == int(bool(expected))
                and row["bytes"] == 32 * row["instances"] and 0 <= row["instances"] <= expected
                and bool(row["instances"]) == bool(expected), "Missing GPU timing or invalid particle workload")
    stats = {}
    for metric in METRICS:
        values = [row[metric] for row in rows]
        require(all(type(v) in (int, float) and math.isfinite(v) and v >= 0 for v in values),
                f"Missing or invalid {metric}")
        values.sort()
        stats[metric] = {f"p{p}": values[math.ceil(p * len(rows) / 100) - 1] for p in (50, 95)}
        require(live["summary"][metric] == {"samples": len(rows), **stats[metric]}, f"Inconsistent {metric} summary")
    conditions = {k: report[k] for k in ("commit", "configuration", "profile", "recipe", "api",
                                          "binary_sha256", "camera", "residency_bytes")}
    # Untracked documents and independent validation scripts cannot affect a loaded scene.
    conditions["tree"] = [entry for entry in report["tree"]
                          if not entry.startswith(("?? .spec/", "?? docs/", "?? tools/validation/"))]
    conditions.update({k: start[k] for k in ("root", "mode", "viewport_width", "viewport_height", "executed_types")})
    conditions.update(features=features, samples=len(rows), warmup_frames=live["warmup_frames"])
    return conditions, {"windows": windows, "verified_at_ready": report["verified_at_ready"], "metrics": stats,
                        "untracked_notes_and_tools": [e for e in report["tree"] if e not in conditions["tree"]]}


def compare(mesh, particles):
    require(len(mesh) == len(particles) > 0, "Supply equally many mesh and particle runs")
    runs = {arm: [] for arm in LEVELS}
    conditions = None
    logs = set()
    for arm, paths in (("mesh", mesh), ("particles", particles)):
        for path in paths:
            report = json.loads(path.read_text(encoding="utf-8-sig"))
            require(report["log"] and report["log"] not in logs, f"Missing or duplicate run: {path}")
            logs.add(report["log"])
            current, result = inspect(report, arm)
            if conditions is None:
                conditions = current
            for key in conditions:
                require(current[key] == conditions[key], f"{path}: mismatched {key}")
            runs[arm].append({"path": str(path), **result})
    metrics = {}
    for metric in METRICS:
        metrics[metric] = {}
        for p in ("p50", "p95"):
            entry = {}
            for arm, cases in runs.items():
                values = [case["metrics"][metric][p] for case in cases]
                entry[arm] = {"median": median(values), "range": [min(values), max(values)]}
            entry["particles_minus_mesh"] = entry["particles"]["median"] - entry["mesh"]["median"]
            metrics[metric][p] = entry
    return {"verdict": "compared", "conditions": conditions, "runs": runs, "metrics": metrics}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arm in LEVELS:
        parser.add_argument("--" + arm, type=Path, nargs="+", required=True)
    args = parser.parse_args()
    try:
        result = compare(args.mesh, args.particles)
    except (OSError, ValueError, KeyError, TypeError, AttributeError, OverflowError) as error:
        print(json.dumps({"verdict": "inconclusive", "reason": str(error)}))
        return 2
    print(json.dumps(result, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
