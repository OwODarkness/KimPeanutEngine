"""Report absolute RGB code errors between two pose-matched Candle Dungeon scene captures."""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image

# Pixel rectangles from the 1275 x 724 crypt_view control, measured from the top left.
REGIONS = {
    "chandelier": (508, 0, 765, 182),
    "left_pier": (0, 150, 160, 586),
    "gate": (598, 305, 678, 398),
    "floor": (542, 483, 733, 719),
    "candles": (225, 374, 482, 709),
}


def read(path):
    with Image.open(path) as image:
        if image.format != "PNG" or image.mode not in ("RGB", "RGBA"):
            raise ValueError(f"Expected a scene RGB or RGBA PNG at {path}")
        return np.asarray(image, dtype=np.int16)[..., :3]


def compare(reference, candidate, crypt_view):
    if reference.shape != candidate.shape:
        raise ValueError(f"Mismatched captures {reference.shape} and {candidate.shape}")
    h, w = reference.shape[:2]
    delta = np.abs(reference - candidate)
    regions = {"frame": (0, 0, w, h)}
    if crypt_view:
        # The camera has a fixed vertical field of view. Keep the optical center fixed.
        scale = h / 724
        for name, (left, top, right, bottom) in REGIONS.items():
            x0 = max(0, round(w / 2 + scale * (left - 637.5)))
            x1 = min(w, round(w / 2 + scale * (right - 637.5)))
            regions[name] = (x0, round(scale * top), x1, round(scale * bottom))
    measurements = {}
    for name, (x0, y0, x1, y1) in regions.items():
        roi = delta[y0:y1, x0:x1]
        if x1 <= x0 or not roi.size:
            raise ValueError(f"Projection excludes {name}")
        y, x, _ = np.unravel_index(np.argmax(roi), roi.shape)
        measurements[name] = {
            "xyxy": [x0, y0, x1, y1],
            "mean": round(float(roi.mean()), 4),
            "p95": float(np.percentile(roi, 95)),
            "max": int(roi.max()),
            "worst_xy": [x0 + int(x), y0 + int(y)],
        }
    return measurements


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exact", type=Path)
    parser.add_argument("sampled", type=Path)
    parser.add_argument("--crypt-view", action="store_true", help="Also check regions for the authored camera")
    parser.add_argument("--max-p95", type=int, help="Fail if any reported p95 exceeds this many codes")
    args = parser.parse_args()
    if args.max_p95 is not None and not 0 <= args.max_p95 <= 255:
        parser.error("Expected --max-p95 between 0 and 255")
    try:
        results = compare(read(args.exact), read(args.sampled), args.crypt_view)
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    print(json.dumps(results))
    if args.max_p95 is not None and any(m["p95"] > args.max_p95 for m in results.values()):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
