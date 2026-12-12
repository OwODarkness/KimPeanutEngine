"""Periodic, seeded material fields for Candle Dungeon. Baking needs NumPy and Pillow."""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[3] / "asset" / "model" / "candle_dungeon"
# Albedo variants share the relief and roughness of their parent finish.
FINISHES = {
    "limestone": ("stone", "wall", "trim", "ruin"),
    "slate": ("slate",),
    "patina": ("bronze", "gold", "iron"),
    "brocade": ("velvet",),
}


def surface_maps(key):
    for finish, variants in FINISHES.items():
        if key in variants:
            return {
                "base_color_texture": f"{key}_albedo.png",
                "normal_texture": f"{finish}_normal.png",
                "roughness_texture": f"{finish}_roughness.png",
            }
    return {}


def bake(key, palette):
    import numpy as np

    size = 512
    rng = np.random.default_rng({"limestone": 771, "slate": 472, "patina": 143, "brocade": 927}[key])
    y, x = (np.indices((size, size)) + 0.5) / size

    def smooth(t):
        t = np.clip(t, 0.0, 1.0)
        return t * t * (3 - 2 * t)

    def noise(n, u=x, v=y):
        # Wrap lattice coordinates, including warped and negative coordinates.
        lattice = rng.uniform(-1, 1, (n, n))
        i, j = np.floor(u * n).astype(int), np.floor(v * n).astype(int)
        a, b = smooth(u * n - i), smooth(v * n - j)
        lo = lattice[j % n, i % n] * (1 - a) + lattice[j % n, (i + 1) % n] * a
        hi = lattice[(j + 1) % n, i % n] * (1 - a) + lattice[(j + 1) % n, (i + 1) % n] * a
        return lo * (1 - b) + hi * b

    def fractures(u, v):
        # Distance difference between the two closest displaced rock cells.
        n = 4
        sites = rng.uniform(0.12, 0.88, (2, n, n))
        nearest = second = np.full_like(x, 100)
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                i, j = np.floor(u * n).astype(int) + dx, np.floor(v * n).astype(int) + dy
                sx, sy = sites[:, j % n, i % n]
                r = np.hypot(u * n - i - sx, v * n - j - sy)
                second = np.minimum(second, np.maximum(r, nearest))
                nearest = np.minimum(r, nearest)
        return second - nearest

    coarse = noise(4) + 0.62 * noise(9) + 0.36 * noise(20)
    grit = noise(64) + 0.65 * noise(115) + 0.44 * noise(219)
    grain = rng.uniform(-1, 1, x.shape)
    warp = 0.039 * noise(5) + 0.011 * noise(19) + 0.0025 * grit
    layer = noise(12, x + warp, y - warp) + 0.6 * noise(36) + 0.28 * grit
    fleck = smooth((grit + 0.4 * grain - 0.68) * 2.1)
    tarnish = smooth((coarse + 0.65 * layer + 0.27 * grain - 0.28) * 1.8)
    if key in ("slate", "limestone"):
        d = fractures(x + warp, y + 0.032 * noise(7) + 0.22 * warp)
        fissure = (1 - smooth(d * 45)) * smooth(0.7 + 1.4 * layer)
        pits = smooth((grit - 0.92 + 0.32 * grain) * 3)
        worn = smooth((layer + 0.09 * grain - 0.05) * 10)
        water = smooth((coarse - 0.12 + 0.19 * layer) * 2.5)
        value = 0.91 + 0.24 * coarse + 0.18 * layer + 0.16 * grit + 0.1 * grain + 0.15 * fleck
        value *= (1 - 0.68 * fissure) * (1 - 0.61 * pits)
        height = 1.25 * layer + 0.54 * worn + 0.27 * grit + 0.09 * grain - 1.6 * fissure - 0.7 * pits
        rough = 0.78 - 0.14 * tarnish + 0.09 * grit
        if key == "slate":
            value *= 1 - 0.42 * water
            rough = 0.5 - 0.29 * water + 0.08 * grit
            height *= 0.47 - 0.34 * water
        tint = np.array([-0.20, -0.1, -0.34])
    elif key == "patina":
        value = 0.98 + 0.21 * coarse + 0.18 * layer + 0.15 * grit + 0.14 * grain
        rough = 0.33 + 0.42 * tarnish + 0.075 * grit
        height = 0.26 * layer + 0.15 * grit + 0.06 * grain + 0.34 * tarnish
        tint = np.array([-0.92, -0.38, 0.47])
    else:
        warp_threads = np.sin(2 * np.pi * x * 144) * np.cos(2 * np.pi * y * 144)
        value = 0.86 + 0.23 * coarse + 0.14 * layer + 0.15 * grain + 0.21 * warp_threads
        rough = 0.85 + 0.05 * grit
        height = 0.24 * layer + 0.18 * warp_threads
        tint = np.array([-0.50, -0.19, -0.1])

    def quantize(a):
        return np.rint(255 * np.clip(a, 0, 1)).astype(np.uint8)

    for name in FINISHES[key]:
        color = np.asarray(palette[name][0]) * np.maximum(0.04, value[..., None])
        color *= 1 + tarnish[..., None] * tint
        srgb = np.where(color <= 0.0031308, color * 12.92, 1.055 * color ** (1 / 2.4) - 0.055)
        yield f"{name}_albedo.png", quantize(srgb)

    # Texture V points up. Bake all three components for normalized mips.
    du = (np.roll(height, 1, 1) - np.roll(height, -1, 1)) / 2
    dv = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) / 2
    normal = np.stack((du, dv, np.ones_like(du)), axis=-1)
    normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
    yield f"{key}_normal.png", quantize(0.5 + 0.5 * normal)
    yield f"{key}_roughness.png", quantize(np.clip(rough, 0.16, 0.96))


def bake_surfaces(palette, check):
    import hashlib

    import numpy as np
    from PIL import Image

    digest = hashlib.sha256()
    if not check:
        ROOT.mkdir(parents=True, exist_ok=True)
    for finish in FINISHES:
        for name, texels in bake(finish, palette):
            path = ROOT / name
            digest.update(name.encode())
            digest.update(texels.tobytes())
            if path.is_file():
                with Image.open(path) as existing:
                    if np.array_equal(np.asarray(existing), texels):
                        continue
            if check:
                raise SystemExit(f"Missing or stale surface map: {path}")
            Image.fromarray(texels).save(path)
    return digest.hexdigest()
