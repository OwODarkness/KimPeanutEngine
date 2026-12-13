"""Measure flicker in Shader Lab captures and compare against an optional control."""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw


def read_frame(path, extent, roi):
    with Image.open(path) as image:
        if image.format != "PNG" or image.mode not in ("RGB", "RGBA") or image.size != extent:
            raise ValueError(f"Expected an RGB or RGBA PNG at {extent} pixels: {path}")
        return np.asarray(image.crop(roi), dtype=np.float32)[..., :3]


def measure(frames, references, extent, roi):
    if len(frames) < 2 or len({p.resolve() for p in frames}) != len(frames):
        raise ValueError("Each sequence needs at least two distinct captures in frame order")
    if references and len(references) != len(frames):
        raise ValueError("Supply one settled reference per captured frame")

    x0, y0, x1, y1 = roi
    change_energy = np.zeros((y1 - y0, x1 - x0), dtype=np.float64)
    reference_energy = np.zeros_like(change_energy) if references else None
    previous = None
    for i, path in enumerate(frames):
        current = read_frame(path, extent, roi)
        if references:
            current -= read_frame(references[i], extent, roi)
            reference_energy += np.mean(current ** 2, axis=2)
        if previous is not None:
            change_energy += np.mean((current - previous) ** 2, axis=2)
        previous = current

    maps = {"temporal_change": np.sqrt(change_energy / (len(frames) - 1))}
    if reference_energy is not None:
        maps["reference_error"] = np.sqrt(reference_energy / len(frames))
    return maps


def summarize(values, roi):
    y, x = np.unravel_index(values.argmax(), values.shape)
    return {
        "rms": float(np.sqrt(np.mean(values ** 2))),
        "pixel_p95": float(np.percentile(values, 95)),
        "peak": float(values[y, x]),
        "peak_xy": [roi[0] + int(x), roi[1] + int(y)],
    }


def compare(frames, control=None, references=None, control_references=None, region=None):
    if not frames:
        raise ValueError("Supply scene_color frames in capture order")
    if control and len(control) != len(frames):
        raise ValueError("The capture and control sequences must have the same length")
    if (control_references and not control) or (control and bool(references) != bool(control_references)):
        raise ValueError("For a moving comparison, supply settled references for both sequences")

    with Image.open(frames[0]) as first:
        width, height = first.size
    x, y, w, h = region if region is not None else (0, 0, width, height)
    if x < 0 or y < 0 or w <= 0 or h <= 0 or x + w > width or y + h > height:
        raise ValueError("Region must be a nonempty rectangle inside the capture")
    extent, roi = (width, height), (x, y, x + w, y + h)
    maps = {"capture": measure(frames, references, extent, roi)}
    if control:
        maps["control"] = measure(control, control_references, extent, roi)

    report = {
        "unit": "8-bit RGB code values",
        "mode": "settled_reference_per_pose" if references else "fixed_camera",
        "extent": extent,
        "region_xywh": [x, y, w, h],
        "frames_per_sequence": len(frames),
        "sequences": {name: {key: summarize(values, roi) for key, values in layers.items()}
                      for name, layers in maps.items()},
    }
    return report, maps


def save_heatmap(path, maps, ceiling):
    panels = [(f"{name} / {key.replace('_', ' ')}", values)
              for name, layers in maps.items() for key, values in layers.items()]
    if path.suffix.lower() != ".png":
        raise ValueError("Heatmap output must end in .png")
    height, width = panels[0][1].shape
    panel_width = max(width, 260)
    max_color = np.array([255, 182, 56], dtype=np.float32)
    image = Image.new("RGB", (panel_width * len(panels), height + 24), (28, 28, 28))
    draw = ImageDraw.Draw(image)
    for i, (label, values) in enumerate(panels):
        color = np.clip(values[..., None] / ceiling, 0, 1) * max_color
        x = i * panel_width
        draw.text((x + 5, 5), f"{label}  (0 to {ceiling:g} codes)", fill="white")
        image.paste(Image.fromarray(color.astype(np.uint8)), (x, 24))
    with path.open("xb") as output:
        image.save(output, format="PNG")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--frames", nargs="+", type=Path, required=True, help="Ordered scene_color PNGs")
    parser.add_argument("--control", nargs="+", type=Path, help="Ordered PNGs with one setting changed")
    parser.add_argument("--references", nargs="+", type=Path, help="Settled PNG at each moving camera pose")
    parser.add_argument("--control-references", nargs="+", type=Path, help="Settled control PNG at each pose")
    parser.add_argument("--region", nargs=4, type=int, metavar=("X", "Y", "W", "H"))
    parser.add_argument("--heatmap", type=Path, help="Write a PNG using the same color scale for all panels")
    parser.add_argument("--heatmap-max", type=float, default=24, help="RGB codes at full heatmap intensity")
    args = parser.parse_args()
    if not np.isfinite(args.heatmap_max) or args.heatmap_max <= 0:
        parser.error("Heatmap scale must be finite and positive")
    try:
        report, maps = compare(args.frames, args.control, args.references, args.control_references, args.region)
        if args.heatmap:
            save_heatmap(args.heatmap, maps, args.heatmap_max)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
