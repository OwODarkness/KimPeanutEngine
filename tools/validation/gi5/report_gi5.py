#!/usr/bin/env python3
"""Summarize the guarded GI5 validation artifacts without starting the engine."""

from pathlib import Path
import json
import subprocess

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


def pixels(name):
    return np.asarray(Image.open(CAPTURES / name))[..., :3].astype(np.float64) / 255


def image_set(fixture, mode, view, count):
    return np.stack([pixels(f"gi5-validation-{fixture}-{mode}-{i}-{view}.png") for i in range(count)])


def inverse_mapping(value):
    return value / np.maximum(1 - value, 1 / 255)


def main():
    cases = [("sponza", "off"), ("sponza", "screen"), ("sponza", "world"),
             ("cornell", "shadow-reference"), ("cornell", "world"), ("sponza259", "world")]
    rows = []
    reports = {}
    for fixture, mode in cases:
        values = [read(BUILD / f"gi5-validation-{fixture}-{mode}-{i}.json") for i in range(1, 4)]
        reports[(fixture, mode)] = values
        for i, report in enumerate(values, 1):
            assert report["count"] == 120 and report["viewport"] == [1920, 1080]
            assert not any(s["path_tracing_enabled"] or s["path_trace_active"] for s in report["samples"])
            rows.append({"fixture": fixture, "mode": mode, "repeat": i,
                         "gpu": report["metrics"]["total_gpu_ms"],
                         "frame": report["metrics"]["frame_total_ms"],
                         "cpu_record": report["metrics"]["cpu_record_ms"],
                         "groups": report["groups"], "sample_count": report["count"]})

    quality = {}
    current_visibility = image_set("cornell", "quality-current", "area_shadow_visibility", 8)
    oracle = image_set("cornell", "quality-shadow-oracle", "area_shadow_raw", 2).mean(0)
    penumbra = (oracle[..., 0] > .02) & (oracle[..., 0] < .98)
    difference = np.abs(current_visibility.mean(0) - oracle)
    quality["visibility"] = {"penumbra_pixels": int(penumbra.sum()),
                             "mae_all": float(difference.mean()),
                             "mae_penumbra": float(difference[penumbra].mean()),
                             "p95_penumbra": float(np.percentile(difference[penumbra], 95)),
                             "temporal_rms_penumbra": float(np.sqrt(current_visibility.var(0)[penumbra].mean()))}
    for view in ("scene_color", "diffuse_source"):
        current = image_set("cornell", "quality-current", view, 8)
        reference = image_set("cornell", "quality-shadow-reference", view, 3).mean(0)
        valid = reference.mean(2) > .02
        error = np.abs(current.mean(0) - reference)
        quality[view] = {"display_mae": float(error[valid].mean()),
                         "display_rms": float(np.sqrt(np.mean(error[valid] ** 2))),
                         "display_mean_ratio": float(current.mean(0)[valid].mean() / reference[valid].mean()),
                         "temporal_rms": float(np.sqrt(current.var(0)[valid].mean()))}

    isolation = {}
    for stage in ("closed-dark", "closed-lit", "open-early", "open-settled", "closed-again-early", "closed-again-settled"):
        image = pixels(f"gi5-validation-thinwall-{stage}-diffuse_irradiance.png")
        radiance = inverse_mapping(image)
        direct = pixels(f"gi5-validation-thinwall-{stage}-diffuse_source.png")
        isolation[stage] = {"approx_linear_mean": float(radiance.mean()),
                            "approx_linear_max": float(radiance.max()), "direct_display_mean": float(direct.mean())}
    lit_mean = isolation["closed-lit"]["approx_linear_mean"]
    isolation["dark_lit_mean_ratio"] = isolation["closed-dark"]["approx_linear_mean"] / lit_mean
    isolation["dark_max_lit_mean_ratio"] = isolation["closed-dark"]["approx_linear_max"] / lit_mean
    quality["isolation"] = isolation

    sweeps = []
    for stage in ("camera-small", "camera-turn", "camera-cut", "camera-restored", "light-shift", "light-away", "light-restored"):
        for state in ("early", "settled"):
            a = pixels(f"gi5-validation-cornell-quality-current-{stage}-{state}-diffuse_source.png")
            b = pixels(f"gi5-validation-cornell-quality-shadow-reference-{stage}-{state}-diffuse_source.png")
            mask = b.mean(2) > .02
            error = np.abs(a - b)
            sweeps.append({"stage": stage, "state": state,
                           "direct_display_mae": float(error[mask].mean() if mask.any() else error.mean())})
    quality["motion"] = sweeps
    traversal = {}
    for view in ("ssgi_hit_class", "ssgi_steps", "probe_acceptance"):
        a = pixels(f"gi5-validation-sponza-traversal-before-0-{view}.png")
        b = pixels(f"gi5-validation-sponza-traversal-after-0-{view}.png")
        traversal[view] = int(np.any(a != b, axis=2).sum())
    quality["traversal_different_pixels"] = traversal

    response = read(BUILD / "gi5-validation-response-world-fast.json")
    lit = inverse_mapping(pixels(Path(response["paths"][0]).name))
    dark = inverse_mapping(pixels(Path(response["paths"][1]).name))
    final = inverse_mapping(pixels(Path(response["paths"][2]).name))
    target = (lit + final) / 2
    h, w = lit.shape[:2]
    roi = (slice(int(h * .65), int(h * .9)), slice(int(w * .25), int(w * .75)), 0)
    response_rows = []
    for record in response["records"]:
        value = inverse_mapping(pixels(Path(record["path"]).name))
        fraction = (value[roi].mean() - dark[roi].mean()) / (target[roi].mean() - dark[roi].mean())
        rms = np.sqrt(np.mean((value[roi] - target[roi]) ** 2)) / np.sqrt(np.mean((target[roi] - dark[roi]) ** 2))
        response_rows.append({"target_offset": record["target_offset"],
                              "gpu_frames_after_capture": record["after"]["gpu_frame_number"] - record["submitted_frame_origin"],
                              "elapsed_upper_bound_seconds": record["elapsed_after_capture"],
                              "mean_energy_fraction": float(fraction), "relative_rms": float(rms)})
    quality["response"] = response_rows
    outside = pixels("gi5-validation-outside-volume-world-fast-world_coverage.png")
    quality["outside_world_coverage_mean"] = float(outside.mean())

    deltas = []
    for i in range(3):
        world = reports[("sponza", "world")][i]["metrics"]
        off = reports[("sponza", "off")][i]["metrics"]
        screen = reports[("sponza", "screen")][i]["metrics"]
        deltas.append({"repeat": i + 1,
                       "gpu_p50_world_minus_off": world["total_gpu_ms"]["p50"] - off["total_gpu_ms"]["p50"],
                       "gpu_p95_world_minus_off": world["total_gpu_ms"]["p95"] - off["total_gpu_ms"]["p95"],
                       "gpu_p50_world_minus_screen": world["total_gpu_ms"]["p50"] - screen["total_gpu_ms"]["p50"],
                       "cpu_record_p95_world_minus_off": world["cpu_record_ms"]["p95"] - off["cpu_record_ms"]["p95"]})

    summary = {"baseline": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(),
               "date": "2026-12-06", "path_tracing": False,
               "working_tree": subprocess.check_output(["git", "status", "--short"], cwd=ROOT, text=True).splitlines(),
               "conditions": "RelWithDebInfo Vulkan, normal optimized validation policy, 1920x1080 scene viewport, canonical fixture cameras, TAA on for performance, 120 warm-up frames per window; no builds/tests during timing",
               "performance": rows, "paired_window_percentile_differences": deltas,
               "percentile_note": "Differences of matched window percentiles are not per-frame delta percentiles; cases collected in separate fresh runtime blocks.",
               "quality": quality,
               "limits": "PNG diagnostics are quantized; inverse Reinhard gives approximate linear values. Mean response does not imply per-pixel convergence. No PT reference was enabled.",
               "payload_mib": {"previous_gi5_conservative_estimate": 249.65, "area_visibility_exact_added": 1920 * 1080 / 4 * 48 / 1048576,
                               "combined_area_tier_conservative_estimate": 249.65 + 1920 * 1080 / 4 * 48 / 1048576,
                               "proposed_limit": 256}}
    (BUILD / "gi5-validation-summary.json").write_text(json.dumps(summary, indent=2) + "\n")

    lines = ["| Fixture / mode | Window | Graph GPU p50 / p95 ms | Frame p50 / p95 ms | Record CPU p50 / p95 ms |",
             "| --- | --- | --- | --- | --- |"]
    for row in rows:
        pair = lambda key: f"{row[key]['p50']:.3f} / {row[key]['p95']:.3f}"
        lines.append(f"| {row['fixture']} / {row['mode']} | {row['repeat']} | {pair('gpu')} | {pair('frame')} | {pair('cpu_record')} |")
    (BUILD / "gi5-validation-summary.md").write_text("\n".join(lines) + "\n")

    fig, axes = plt.subplots(1, 2, figsize=(11, 4.1), layout="constrained")
    for axis, selected, labels in ((axes[0], cases[:3], ["GI off", "Screen only", "GI5"]),
                                   (axes[1], cases[3:5], ["64-query shadows", "Reconstructed"])):
        medians = [np.median([v["metrics"]["total_gpu_ms"]["p50"] for v in reports[key]]) for key in selected]
        tails = [max(v["metrics"]["total_gpu_ms"]["p95"] for v in reports[key]) for key in selected]
        x = np.arange(len(selected))
        axis.bar(x, medians, width=.55, color=["#778899", "#587bb5", "#32816b"][:len(x)])
        axis.scatter(x, tails, marker="_", s=350, linewidths=2, color="#202020", label="Worst window p95")
        axis.axhline(16.67, linestyle="--", color="#bb5555", linewidth=1, label="16.67 ms")
        axis.set_xticks(x, labels)
        axis.set_ylim(0, max(19, max(tails) * 1.2))
        axis.set_ylabel("Graph GPU time (ms)")
        for index, value in enumerate(medians):
            axis.text(index, max(.4, value - 1.2), f"{value:.2f}", ha="center", fontsize=10, color="white", weight="semibold")
        axis.spines[["top", "right"]].set_visible(False)
    axes[0].set_title("Sponza — current quality settings")
    axes[1].set_title("Cornell — matched GI5, changed shadows")
    axes[0].legend(fontsize=8, loc="upper left")
    fig.suptitle("GI5 validation | 1080p Vulkan | path tracing disabled", fontsize=12)
    fig.savefig(CAPTURES / "gi5-validation-performance.png", dpi=160)
    plt.close(fig)
    print("\n".join(lines))
    print(json.dumps({"visibility": quality["visibility"], "leakage_ratio": isolation["dark_lit_mean_ratio"],
                      "response_first": response_rows[0], "payload": summary["payload_mib"]}))


if __name__ == "__main__":
    main()
