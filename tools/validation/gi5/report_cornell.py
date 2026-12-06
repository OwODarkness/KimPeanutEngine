#!/usr/bin/env python3
"""Report the matched static Cornell PT/GI5 comparison."""

import json
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[3]
BUILD = ROOT / "build"
CAPTURES = ROOT / "save/screenshots/validation"


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def image(name):
    return np.asarray(Image.open(CAPTURES / name))[..., :3].astype(np.float64) / 255


def main():
    rows = []
    for mode in ("pt1", "pt4", "gi5"):
        reports = [read(BUILD / f"cornell-pt-gi5-{mode}-{i}.json") for i in range(1, 4)]
        rows.append({"mode": mode,
                     "gpu_p50_ms": float(np.median([v["metrics"]["total_gpu_ms"]["p50"] for v in reports])),
                     "gpu_worst_window_p95_ms": max(v["metrics"]["total_gpu_ms"]["p95"] for v in reports),
                     "frame_p50_ms": float(np.median([v["metrics"]["frame_total_ms"]["p50"] for v in reports])),
                     "frame_worst_window_p95_ms": max(v["metrics"]["frame_total_ms"]["p95"] for v in reports),
                     "cpu_record_p50_ms": float(np.median([v["metrics"]["cpu_record_ms"]["p50"] for v in reports])),
                     "windows": [{"gpu": v["metrics"]["total_gpu_ms"], "frame": v["metrics"]["frame_total_ms"]} for v in reports]})
    reference = image("cornell-pt-gi5-pt-reference-8192.png")
    earlier = image("cornell-pt-gi5-pt-reference-4096.png")
    gi = image("cornell-pt-gi5-gi5-0.png")
    assert reference.shape == gi.shape == (1080, 1920, 3)
    room = (slice(24, 1080), slice(380, 1450))
    error = gi[room] - reference[room]
    rmse = float(np.sqrt(np.mean(error ** 2)))
    quality = {"room_display_mae": float(np.abs(error).mean()), "room_display_rmse": rmse,
               "room_display_psnr_db": float(-20 * np.log10(max(rmse, 1e-12))),
               "pt_reference_display_rmse_earlier_vs_final": float(np.sqrt(np.mean((earlier[room] - reference[room]) ** 2)))}
    regions = {"ceiling": (700, 80, 1150, 150), "back_wall": (700, 300, 1150, 450),
               "tall_box_front": (770, 530, 920, 850), "small_box_front": (950, 800, 1150, 990),
               "lower_floor_contact": (800, 1045, 1250, 1075)}
    for name, (x0, y0, x1, y1) in regions.items():
        a, b = gi[y0:y1, x0:x1], reference[y0:y1, x0:x1]
        quality[name] = {"pt_display_mean": float(b.mean()), "gi5_display_mean": float(a.mean()),
                         "mean_ratio": float(a.mean() / max(b.mean(), 1e-8)),
                         "display_mae": float(np.abs(a - b).mean())}
    captures = [read(BUILD / f"cornell-pt-gi5-pt-reference-{n}-capture.json") for n in (4096, 8192)]
    samples = captures[-1]["before"]["path_trace_samples"]
    result = {"fixture": "level/gi2_cornell.level", "viewport": [1920, 1080],
              "configuration": "RelWithDebInfo", "api": "vulkan", "taa": False,
              "camera": "(0,2.65,5.5), pitch 0, yaw -90, FOV 52", "pt_bounces": 8,
              "pt_reference_samples_at_least": samples, "performance": rows, "quality": quality,
              "gi5_gpu_reduction_vs_pt4": 1 - rows[2]["gpu_p50_ms"] / rows[1]["gpu_p50_ms"],
              "gi5_gpu_cost_ratio_vs_pt1": rows[2]["gpu_p50_ms"] / rows[0]["gpu_p50_ms"],
              "note": "Static-scene per-frame 1/4-spp PT costs; quality image uses progressive accumulated PT. PNG display-domain metrics, no exposure matching or image alignment. p50 is median of window medians; p95 is worst of three window p95s. PT restored disabled afterward."}
    (BUILD / "cornell-pt-gi5-summary.json").write_text(json.dumps(result, indent=2) + "\n")
    fig, axes = plt.subplots(1, 2, figsize=(10, 5.1), layout="constrained")
    for axis, pixels, title in ((axes[0], reference, f"Path tracing reference | {samples:,}+ samples"),
                                (axes[1], gi, "GI5 | settled screen and world probes")):
        axis.imshow(pixels[:, 350:1480])
        axis.set_title(title, fontsize=11)
        axis.axis("off")
    fig.suptitle("Cornell Box — same camera, light and exposure | 1080p Vulkan", fontsize=12)
    fig.savefig(CAPTURES / "cornell-pt-gi5-quality-comparison.png", dpi=180)
    plt.close(fig)
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
