"""Assemble the matched Animals captures; source PNGs are never modified."""

import json
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from PIL import Image

ROOT = Path(__file__).resolve().parents[3]
DIRECTORY = ROOT / "save/screenshots/validation"


def main():
    report = json.loads((ROOT / "save/validation/cluster_geometry/cg4/animals-lod-psnr-ssim.json").read_text())
    traditional = report["results"]["traditional_lod"]["render_quality"]
    cluster = report["results"]["gpu_1px"]["render_quality"]
    fig, axes = plt.subplots(2, 3, figsize=(21, 10.9), dpi=160, facecolor="#151920")
    fig.subplots_adjust(left=.022, right=.978, bottom=.075, top=.855, wspace=.025, hspace=.13)
    modes = ["source", "traditional_lod", "gpu_1px"]
    headers = ["Full-resolution mesh", "Traditional mesh LOD", "Lightweight Nanite"]
    counts = ["8,267,234 triangles", "462,736 triangles / conventional draws",
              "462,750 triangles / 3,970 clusters"]
    for row, view in enumerate(["scene_color", "triangles"]):
        for col, mode in enumerate(modes):
            image = Image.open(DIRECTORY / f"cg4-optimized-animals-{mode}-{view}.png")
            axes[row, col].imshow(image.crop((420, 385, 1455, 1045)), interpolation="nearest")
            axes[row, col].axis("off")
    scores = [None, traditional["foreground"], cluster["foreground"]]
    for col, score in enumerate(scores):
        text = ("Reference\nPSNR ∞ dB  |  SSIM 1.0000" if score is None else
                f"Foreground vs. full mesh\nPSNR {score['psnr_db']:.2f} dB  |  SSIM {score['ssim']:.4f}")
        axes[0, col].text(.025, .035, text, transform=axes[0, col].transAxes,
                          ha="left", va="bottom", color="white", fontsize=13,
                          linespacing=1.5, bbox={"facecolor": "#151920", "alpha": .85,
                                               "edgecolor": "none", "pad": 9})
    fig.text(.5, .978, "ANIMALS / FULL MESH vs. TRADITIONAL LOD vs. LIGHTWEIGHT NANITE",
             ha="center", va="top", color="white", fontsize=24, fontweight="bold")
    for col, (title, count) in enumerate(zip(headers, counts)):
        position = axes[0, col].get_position()
        x = (position.x0 + position.x1) * .5
        fig.text(x, .926, title, ha="center", va="top", color="white", fontsize=19, fontweight="bold")
        fig.text(x, .892, count, ha="center", va="top", color="#b4bdcc", fontsize=13)
    for row, label in enumerate(["RENDER RESULT", "TRIANGLE VISUALIZATION"]):
        fig.text(.022, axes[row, 0].get_position().y1 + .012, label,
                 ha="left", va="bottom", color="#b4bdcc", fontsize=12, fontweight="bold")
    fig.text(.5, .035, "Lightweight Nanite vs. full: -94.4% triangles / -53.8% GPU timed-pass cost",
             ha="center", va="center", color="#9de1ba", fontsize=21, fontweight="bold")
    output = DIRECTORY / "cg4-animals-full-traditional-cluster-comparison-psnr-ssim.png"
    fig.savefig(output, facecolor=fig.get_facecolor(), dpi=160)
    plt.close(fig)
    print(output)


if __name__ == "__main__":
    main()
