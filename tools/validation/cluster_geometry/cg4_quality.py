"""Compare matched Animals PNG captures; never change source images."""

import argparse
import json
import math
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.ndimage import binary_dilation, binary_erosion
from skimage.metrics import structural_similarity


def psnr(error):
    mse = float(np.mean(np.square(error.astype(np.float64))))
    return 10 * math.log10(255 ** 2 / mse) if mse else None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--directory", type=Path, default=Path("save/screenshots/validation"))
    parser.add_argument("--prefix", default="cg4-optimized-animals")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--modes", nargs="+", default=["gpu_full", "gpu_1px", "gpu_4px"])
    args = parser.parse_args()

    def read(mode, view):
        return np.asarray(Image.open(args.directory / f"{args.prefix}-{mode}-{view}.png"))[:, :, :3]

    views = ["scene_color", "base_color", "world_normal", "linear_depth"]
    reference = {view: read("source", view) for view in views}
    source_mask = np.any(reference["world_normal"] != 0, axis=2)
    candidates = {mode: {view: read(mode, view) for view in views} for mode in args.modes}
    comparison_mask = source_mask.copy()
    for candidate in candidates.values():
        comparison_mask |= np.any(candidate["world_normal"] != 0, axis=2)
    neighborhood = np.ones((3, 3), dtype=bool)
    results = {}
    for mode in args.modes:
        candidate = candidates[mode]
        mask = np.any(candidate["world_normal"] != 0, axis=2)
        union = source_mask | mask
        mode_result = {
            "foreground_pixels": int(mask.sum()),
            "interior_missing_pixels": int((binary_erosion(source_mask, neighborhood) & ~mask).sum()),
            "silhouette_beyond_one_pixel": int(((source_mask & ~binary_dilation(mask, neighborhood)) |
                                                  (mask & ~binary_dilation(source_mask, neighborhood))).sum()),
            "views": {},
        }
        for view in views:
            a, b = reference[view], candidate[view]
            if a.shape != b.shape:
                raise ValueError("Capture resolution changed")
            error = np.abs(a.astype(np.int16) - b.astype(np.int16))
            foreground = error[union]
            mse = float(np.mean(foreground.astype(np.float64) ** 2))
            mode_result["views"][view] = {
                "identical": bool(np.array_equal(a, b)),
                "mean_error_255": float(error.mean()),
                "foreground_mean_error_255": float(foreground.mean()),
                "foreground_p99_error_255": float(np.quantile(foreground, .99)),
                "max_error_255": int(error.max()),
                "different_pixels": int(np.any(error != 0, axis=2).sum()),
                "foreground_psnr_db": 10 * math.log10(255 ** 2 / mse) if mse else None,
            }
        a, b = reference["scene_color"], candidate["scene_color"]
        ssim, ssim_map = structural_similarity(a, b, data_range=255, channel_axis=-1,
            win_size=11, gaussian_weights=True, sigma=1.5, K1=.01, K2=.03,
            use_sample_covariance=False, full=True)
        valid_mask = comparison_mask.copy()
        valid_mask[:5, :] = valid_mask[-5:, :] = False
        valid_mask[:, :5] = valid_mask[:, -5:] = False
        error = a.astype(np.float64) - b.astype(np.float64)
        mode_result["render_quality"] = {
            "full_image": {"psnr_db": psnr(error), "ssim": float(ssim)},
            "foreground": {"psnr_db": psnr(error[comparison_mask]),
                           "ssim": float(ssim_map.mean(axis=2)[valid_mask].mean())},
        }
        results[mode] = mode_result
    result = {
        "schema": 1, "reference": f"{args.prefix}-source",
        "viewport": [source_mask.shape[1], source_mask.shape[0]],
        "source_foreground_pixels": int(source_mask.sum()),
        "comparison_foreground_pixels": int(comparison_mask.sum()),
        "method": "RGB PNG differences; nonzero world-normal mask, 3x3 erosion/dilation. Depth is an RGBA8 diagnostic, not world-space precision proof.",
        "render_quality_method": {
            "input": "Uncropped 1920x1080 scene_color PNG RGB code values, range 0..255; no resizing, alignment, or linearization",
            "reference": "Full-resolution source mesh",
            "ssim": "Mean RGB-channel SSIM; Gaussian 11x11 window, sigma=1.5, K1=.01, K2=.03, population covariance; outer 5 pixels excluded",
            "foreground": "Same union of source and every compared candidate world-normal masks; PSNR over masked RGB samples, SSIM-map average over masked window centers",
            "identical_psnr": "null represents positive infinity (zero MSE)",
        },
        "results": results,
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
