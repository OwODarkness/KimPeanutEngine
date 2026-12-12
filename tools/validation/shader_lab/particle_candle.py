"""Check a controlled single-candle scene_color capture set against its authored wick."""

import argparse
import json
import math
from pathlib import Path

import numpy as np
from PIL import Image

ASSET = Path(__file__).resolve().parents[3] / "asset"
LEVEL = ASSET / "level/particles.level"
LABELS = ("off", "on", "bend", "repeat", "hidden")


def project(camera, tip, width, height):
    """RenderCamera's pitch/yaw basis, vertical FOV and a top-left pixel origin."""
    pose = camera["transform"]
    pitch, yaw, roll = np.radians(pose["rotation_degrees"])
    if camera["projection"] != "perspective" or roll or abs(pitch) >= math.pi / 2:
        raise ValueError("Use the authored upright perspective candle camera")
    forward = np.array([math.cos(pitch) * math.cos(yaw), math.sin(pitch), math.cos(pitch) * math.sin(yaw)])
    right = np.cross(forward, [0, 1, 0])
    right /= np.linalg.norm(right)
    relative = tip - pose["position"]
    depth = relative @ forward
    if not camera["near_plane"] < depth < camera["far_plane"]:
        raise ValueError("The wick tip is outside the camera depth range")
    focal = height / (2 * math.tan(math.radians(camera["field_of_view_degrees"]) / 2))
    pixel = [width / 2 + focal * (relative @ right) / depth,
             height / 2 - focal * (relative @ np.cross(right, forward)) / depth]
    if not (0 <= pixel[0] < width and 0 <= pixel[1] < height):
        raise ValueError("The wick tip projects outside the captured viewport")
    return pixel, focal / depth


def placement(level, width, height):
    objects = {obj["id"]: obj for obj in level["objects"]}
    wick = objects["wick"]
    pose = wick["transform"]
    if pose["rotation_degrees"] != [0, 0, 0] or pose["scale"] != [1, 1, 1]:
        raise ValueError("This fixture requires an unrotated unit-scale wick")
    path = ASSET / wick["model"]
    vertices = np.array([[float(x) for x in line.split()[1:4]]
                         for line in path.read_text().splitlines() if line.startswith("v ")])
    if len(vertices) < 2:
        raise ValueError("Missing wick vertices")
    vertices += pose["position"]
    # Each horizontal ring is a cross section of the bent wick.
    centers = np.array([vertices[vertices[:, 1] == y].mean(axis=0) for y in np.unique(vertices[:, 1])])
    if len(centers) < 2:
        raise ValueError("Missing distinct wick rings")
    tip = centers[-1]
    pixel, scale = project(objects["candle_view"], tip, width, height)
    origin = np.asarray(objects["wick_flame"]["transform"]["position"], dtype=float)
    axis = np.array([np.interp(origin[1], centers[:, 1], centers[:, i]) for i in range(3)])
    return {"tip_world": tip.round(8).tolist(), "tip_px": pixel, "emitter_world": origin.tolist(),
            "distance_to_wick": float(np.linalg.norm(origin - axis)),
            "height_from_tip": float(origin[1] - tip[1]), "contact_radius_px": max(2.0, scale * 0.015)}


def silhouette(image, off, wick, label, issues):
    # Positive display-code differences exclude the static lights and warm wax.
    r, g, b = np.moveaxis(image - off, -1, 0)
    body = (r >= 64) & (r - b >= 16)
    blue = (b >= 64) & (b - r >= 16) & (b - g >= 12)
    y, x = np.nonzero(body)
    by, bx = np.nonzero(blue)
    wx, wy = wick["tip_px"]
    distance = np.hypot(bx + 0.5 - wx, by + 0.5 - wy)
    near = int(np.count_nonzero(distance <= wick["contact_radius_px"]))
    measured = {"warm_pixels": int(x.size), "blue_pixels": int(bx.size), "blue_near_wick": near,
                "blue_gap_px": float(distance.min()) if distance.size else None}
    if near < max(3, 0.04 * wick["contact_radius_px"] ** 2):
        issues[f"{label}.attachment"] = "Check the blue base against the projected wick tip and inspect opaque depth."
    if y.size < 16 or np.ptp(y) < 10:
        issues[f"{label}.body"] = "Check spawn, held tick, exposure and warm emission in render.particles."
        return measured
    top = int(y.min())
    height = int(np.ptp(y)) + 1
    widths = body[top:top + height].sum(axis=1)
    tip_width = float(np.median(widths[:max(1, height // 7)]))
    middle = float(np.median(widths[height // 2:3 * height // 4]))
    warm = float(np.mean(g[body] >= 40))
    gap = float(np.hypot(x + 0.5 - wx, y + 0.5 - wy).min())
    measured.update(height_px=height, tip_width_px=tip_width, body_width_px=middle,
                    warm_gap_px=gap, warm_green_fraction=warm,
                    centroid_px=[float(x.mean() + 0.5), float(y.mean() + 0.5)])
    if warm < 0.25:
        issues[f"{label}.color"] = "Check warm core green contribution, tint and exposure."
    if middle <= 0 or tip_width >= 0.8 * middle or not 1.1 * middle <= height <= 6 * middle:
        issues[f"{label}.taper"] = "Check age-based narrowing, half_size and lift relative to lifetime."
    if gap > 2 * wick["contact_radius_px"] or top >= wy:
        issues[f"{label}.rise"] = "Align the bottom of the warm body with the wick and check upward travel."
    return measured


def analyze(frames, level):
    off = frames["off"]
    if any(frames[key].shape != off.shape for key in LABELS):
        raise ValueError("Expected five equal-size, uncropped scene_color images")
    height, width, _ = off.shape
    wick = placement(level, width, height)
    issues = {}
    if wick["distance_to_wick"] > 0.006 or not -0.018 <= wick["height_from_tip"] <= 0.004:
        issues["placement_3d"] = "Move wick_flame onto the upper wick centerline. Check world XYZ, including depth."
    result = {"extent": [width, height], "wick": wick}
    for label in ("on", "bend"):
        result[label] = silhouette(frames[label], off, wick, label, issues)
    if all("centroid_px" in result[k] for k in ("on", "bend")):
        motion = math.dist(result["on"]["centroid_px"], result["bend"]["centroid_px"])
        result["motion_px"] = motion
        if not max(0.5, height * 0.001) <= motion <= result["on"]["height_px"] * 0.5:
            issues["motion"] = "Hold two different settled ticks with a fixed camera. Inspect draft and lift variation."
    for metric, candidate, reference, advice in (
        ("replay", "repeat", "on", "Restart with the same seed, pose and tick. Disable temporal history."),
        ("occlusion", "hidden", "off", "Check opaque depth sampling and move all particles behind the occluder."),
    ):
        delta = np.abs(frames[candidate] - frames[reference]).max(axis=2)
        result[metric] = {"max_code": int(delta.max()), "changed_pixels": int(np.count_nonzero(delta))}
        if delta.any():
            issues[metric] = advice
    result["issues"] = issues
    result["verdict"] = "review" if issues else "checks_met"
    return result


def compare(prefix, level_path=LEVEL):
    frames = {}
    for key in LABELS:
        with Image.open(f"{prefix}-{key}.png") as image:
            frames[key] = np.asarray(image.convert("RGB"), dtype=np.int16)
    return analyze(frames, json.loads(level_path.read_text(encoding="utf-8-sig")))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--prefix", type=Path, required=True)
    parser.add_argument("--level", type=Path, default=LEVEL, help="Matching single-candle fixture revision")
    args = parser.parse_args()
    try:
        result = compare(args.prefix, args.level)
    except (OSError, ValueError, KeyError, TypeError, IndexError, ZeroDivisionError) as error:
        print(json.dumps({"verdict": "inconclusive", "reason": str(error)}))
        return 2
    print(json.dumps(result, indent=2))
    return int(bool(result["issues"]))


if __name__ == "__main__":
    raise SystemExit(main())
