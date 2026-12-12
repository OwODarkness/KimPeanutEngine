"""Compare a GI partition leak in an original scene and a reduced fixture.

Run with two manifests referencing render.lab.measure_gi reports or linear .npy files.
"""

import argparse
import json
import math
from pathlib import Path


def coordinates(values, size):
    if not isinstance(values, list) or len(values) != size or any(type(v) is not int or v < 0 for v in values):
        raise ValueError(f"Expected {size} nonnegative pixel coordinates")
    return values


def measure(path, roi):
    """Measure native linear luminance over a fixed pixel rectangle."""
    import numpy as np

    if path.suffix != ".npy":
        raise ValueError("Expected a linear float .npy plane")
    plane = np.load(path, mmap_mode="r", allow_pickle=False)
    if not isinstance(plane, np.ndarray) or plane.dtype.kind != "f" or not (
        plane.ndim == 2 or (plane.ndim == 3 and plane.shape[2] in (3, 4))
    ):
        raise ValueError(f"{path.name} requires float Y, RGB or RGBA")
    x, y, w, h = coordinates(roi, 4)
    if w == 0 or h == 0 or x + w > plane.shape[1] or y + h > plane.shape[0]:
        raise ValueError(f"Empty or out-of-bounds ROI in {path.name}")
    values = plane[y:y+h, x:x+w]
    if values.ndim == 3:
        values = values[..., :3]
    if not np.isfinite(values).all() or np.any(values < 0):
        raise ValueError(f"Nonfinite or negative ROI sample in {path.name}")
    values = values.astype(np.float64)
    if values.ndim == 3:
        values = values @ [0.2126, 0.7152, 0.0722]
    row, col = np.unravel_index(values.argmax(), values.shape)
    return {"mean": float(values.mean()), "p95": float(np.percentile(values, 95)),
            "max": float(values[row, col]), "worst_xy": [x + int(col), y + int(row)],
            "pixels": values.size, "extent": list(plane.shape[:2][::-1])}


def report_sample(sample, roi):
    x, y, w, h = roi
    width, height = coordinates(sample["extent"], 2)
    px, py = coordinates(sample["worst_xy"], 2)
    if (type(sample["pixels"]) is not int or sample["pixels"] != w * h or w * h > 1_000_000
            or not x <= px < x + w <= width or not y <= py < y + h <= height):
        raise ValueError("Report extent, pixel count or worst pixel disagrees with ROI")
    mean, p95, peak = sample["mean"], sample["p95"], sample["max"]
    if (any(type(v) not in (float, int) or not math.isfinite(v) or v < 0 for v in (mean, p95, peak))
            or max(mean, p95) > peak * (1 + 1e-6) or mean * w * h * (1 + 1e-6) < peak):
        raise ValueError("Invalid linear luminance statistics")
    return {k: sample[k] for k in ("mean", "p95", "max", "extent", "pixels", "worst_xy")}


def load_report(folder, frame, roi):
    name = Path(frame["report"])
    if name.anchor or name.suffix != ".json" or "irradiance" in frame or "source" in frame:
        raise ValueError("Specify a relative .json report or .npy files per frame")
    data = json.loads((folder / name).read_text(encoding="utf-8-sig"))
    if (data["schema"] != "render.lab.v1" or data["operation"] != "measure_gi"
            or data["state"] != "completed" or data["terminal"] is not True):
        raise ValueError(f"{name} is not a completed measure_gi report")
    if data.get("space", "linear") != "linear" or data.get("metric_origin", "top_left") != "top_left":
        raise ValueError(f"{name} requires linear measurements from the top left")
    if (type(data["capture_frame"]) is not int or data["capture_frame"] != frame["frame"]
            or coordinates(data["roi"], 4) != coordinates(roi, 4)):
        raise ValueError(f"{name} frame or ROI disagrees with manifest")
    if not isinstance(data["selection"], str) or not data["selection"].strip():
        raise ValueError(f"{name} missing graph selection")
    irradiance = report_sample(data["irradiance"], roi)
    source = report_sample(data["source"], roi)
    extent = coordinates(data.get("extent", irradiance["extent"]), 2)
    if irradiance["extent"] != extent or source["extent"] != extent:
        raise ValueError(f"{name} capture, source and irradiance extents differ")
    return data["selection"], irradiance, source


def analyze(path):
    manifest = json.loads(path.read_text(encoding="utf-8-sig"))
    if manifest["space"] != "linear" or manifest["path_trace"] is not False:
        raise ValueError("Requires linear captures with path tracing off")
    context = {k: manifest[k] for k in ("scene", "revision", "gi_mode", "shadow_mode")}
    if not all(isinstance(v, str) and v.strip() for v in context.values()):
        raise ValueError("Scene, revision and effective modes are required")
    if context["gi_mode"] not in ("ssgi", "screen_probes", "world"):
        raise ValueError("Unknown or inactive GI mode")
    limits = {k: manifest["limits"][k] for k in ("max_leak_ratio", "min_open_gain", "max_direct")}
    if any(type(v) not in (float, int) or not math.isfinite(v) or v < 0 for v in limits.values()):
        raise ValueError("Limits must be finite and nonnegative")
    if limits["min_open_gain"] == 0:
        raise ValueError("A positive opening response is required")
    states = ("closed", "open", "reclosed")
    roi = manifest["receiver_roi"]
    frames, samples, sources = {}, {}, {}
    for state in (*states, "lit"):
        frame = manifest["frames"][state]
        if type(frame["frame"]) is not int or frame["frame"] < 0 or frame["settled"] is not True:
            raise ValueError(f"Invalid or unsettled {state} frame")
        rect = manifest["lit_roi"] if state == "lit" else roi
        direct = state in ("closed", "reclosed")
        frames[state] = {"frame": frame["frame"]}
        if "report" in frame:
            selection, samples[state], source = load_report(path.parent, frame, rect)
            if selection != context.setdefault("selection", selection):
                raise ValueError("Graph selection changed within scene")
            frames[state]["report"] = frame["report"]
            if direct:
                sources[state] = source
        else:
            frames[state]["irradiance"] = frame["irradiance"]
            samples[state] = measure(path.parent / frame["irradiance"], rect)
            if direct:
                frames[state]["source"] = frame["source"]
                sources[state] = measure(path.parent / frame["source"], rect)
    ids = [frames[s]["frame"] for s in states]
    if not ids[0] < ids[1] < ids[2]:
        raise ValueError("Receiver frames must be ordered closed, open, reclosed")
    planes = [path.parent / frames[s]["irradiance"] for s in states if "irradiance" in frames[s]]
    if len({p.resolve() for p in planes}) != len(planes):
        raise ValueError("Each receiver frame needs its own irradiance file")
    lit = samples.pop("lit")
    if any(v["extent"] != samples["closed"]["extent"] for v in (*samples.values(), *sources.values())):
        raise ValueError("Receiver and direct-source extents changed")
    if not math.isfinite(lit["mean"]) or lit["mean"] <= 1e-6:
        raise ValueError("Lit reference is too dark to normalize")

    for sample in samples.values():
        sample["leak_ratio"] = sample["mean"] / lit["mean"]
        sample["p95_ratio"] = sample["p95"] / lit["mean"]
        if not math.isfinite(sample["leak_ratio"]) or not math.isfinite(sample["p95_ratio"]):
            raise ValueError("Nonfinite irradiance ratio")
    if not all(math.isfinite(s["mean"]) for s in sources.values()):
        raise ValueError("Nonfinite source mean")
    closed, opened, reclosed = (samples[s]["leak_ratio"] for s in states)
    gain = opened - max(closed, reclosed)
    reasons = []
    if any(s["max"] > limits["max_direct"] for s in sources.values()):
        reasons.append("direct_source_not_dark")
    if gain < limits["min_open_gain"]:
        reasons.append("weak_or_reversed_open_response")
    breached = [ratio > limits["max_leak_ratio"] for ratio in (closed, reclosed)]
    if breached[0] != breached[1]:
        reasons.append("inconsistent_reclosure")
    return {**context, "limits": limits, "frames": frames, "receiver_roi": roi,
            "lit_roi": manifest["lit_roi"], "lit": lit, "receiver": samples, "direct": sources,
            "open_gain": gain, "reclosure_delta": reclosed - closed, "reasons": reasons,
            "leak": None if reasons else all(breached)}


def compare(original, reduced):
    report = {"schema": "shader_lab.gi_isolation.v1", "verdict": "inconclusive", "reasons": []}
    for role, path in (("original", original), ("reduced", reduced)):
        try:
            result = analyze(path)
            report[role] = result
            report["reasons"].extend(f"{role}.{reason}" for reason in result["reasons"])
        except (OSError, ValueError, KeyError, TypeError, OverflowError, EOFError, ImportError) as exc:
            report["reasons"].append(f"{role}: {exc}")
    if report["reasons"]:
        return report
    a, b = report["original"], report["reduced"]
    for key in ("revision", "gi_mode", "shadow_mode"):
        if a[key] != b[key]:
            report["reasons"].append(f"mismatched_{key}")
    if a["scene"] == b["scene"]:
        report["reasons"].append("same_scene")
    if not a["leak"]:
        report["reasons"].append("original_failure_missing")
    if not report["reasons"]:
        report["verdict"] = "reproduced" if b["leak"] else "not_reproduced"
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("original", type=Path)
    parser.add_argument("reduced", type=Path)
    args = parser.parse_args()
    report = compare(args.original, args.reduced)
    print(json.dumps(report, indent=2, allow_nan=False))
    return {"reproduced": 0, "not_reproduced": 1, "inconclusive": 2}[report["verdict"]]


if __name__ == "__main__":
    raise SystemExit(main())
