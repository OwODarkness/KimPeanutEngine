# GI partition isolation

Use this offline comparator to test whether a smaller fixture shows the same **excess closed-wall GI** as the original scene. The [Shader Lab plan](../../../docs/render/.plan/SL1.md#gi-example-from-sponza-to-cornell-box) recommends `gi5_thin_wall.level` for this trigger. Use a Cornell variant only if it has the same partition intervention.

```powershell
python -B tools/validation/shader_lab/gi_isolation.py original.json reduced.json
python -B tools/validation/shader_lab/gi_isolation_test.py -v
```

## Capture each region

Use the live engine command interface with the scene and camera already set. Wait for residency and GI history to settle after each change. For a receiver at `[180, 220, 32, 24]` the sequence is

1. Run `render.lab.describe` with `{}` and copy `data.lab.gi_selection`.
2. Run `render.lab.measure_gi` with `{"selection":"<gi_selection>","x":180,"y":220,"width":32,"height":24}`. Use the actual selection and record the returned `data.lab.experiment`.
3. Poll `render.lab.report` with that experiment ID, for example `{"experiment":7}`, until `data.lab.terminal` is true. If `state` is `completed`, save the **inner `data.lab` object** as `closed.json`. Copy its `capture_frame` to the manifest.
4. Repeat for a lit reference with the wall closed, the receiver with the wall open and the receiver after reclosing. Use a fresh file for each capture. Keep the graph selection fixed within a scene.

Rectangles are `[x, y, width, height]` in pixels from the top left. Native measurements allow up to 1,000,000 pixels per region. Keep the receiver camera fixed through closed, open and reclosed. The lit reference can use a separate camera. Each native report measures both `diffuse_irradiance` and `diffuse_source` in the same region of the same frame.

## Compare scenes

Use Python 3 and two manifests. Each path is relative to its own manifest. The example limits and frame IDs are illustrative. Set limits independently from known-good measurements **before** testing.

```json
{
  "scene": "asset/level/sponza.level",
  "revision": "replace-with-build-and-shader-revision",
  "space": "linear",
  "path_trace": false,
  "gi_mode": "world",
  "shadow_mode": "ray_query",
  "receiver_roi": [180, 220, 32, 24],
  "lit_roi": [320, 140, 32, 24],
  "limits": {"max_leak_ratio": 0.05, "min_open_gain": 0.1, "max_direct": 0.001},
  "frames": {
    "closed": {"frame": 200, "settled": true, "report": "closed.json"},
    "lit": {"frame": 320, "settled": true, "report": "lit.json"},
    "open": {"frame": 500, "settled": true, "report": "open.json"},
    "reclosed": {"frame": 680, "settled": true, "report": "reclosed.json"}
  }
}
```

Record the effective `gi_effective_mode` as `ssgi` (1), `screen_probes` (2) or `world` (3), and the actual shadow mode. Match these and the revision across scenes. Check camera, probe spacing, wall thickness, grid alignment and visibility separately. The script cannot verify those conditions.

Each scene uses its own lit mean as denominator. Both closed mean ratios must exceed `max_leak_ratio` for a leak. The open ratio must exceed the larger closed ratio by at least `min_open_gain`. Each closed source maximum must stay at or below `max_direct` in linear units. Inspect p95, worst pixel coordinates and the reclosure delta in the JSON output.

| Verdict | Exit | Interpretation |
| --- | --- | --- |
| `reproduced` | 0 | Both scenes repeat the failure with valid controls. This is evidence for the same symptom. |
| `not_reproduced` | 1 | The original fails and the reduced fixture is clean. Keep reducing the original. |
| `inconclusive` | 2 | Check `reasons` for invalid inputs, missing original failure, inconsistent reclosure or failed controls. |

## Offline arrays

For external linear arrays, replace a frame's `"report": "closed.json"` with `"irradiance": "closed.npy", "source": "closed-source.npy"`. Only closed and reclosed require same-frame source arrays. Use floating-point H×W luminance, H×W×3 linear RGB or H×W×4 RGBA (alpha ignored). RGB uses Rec. 709 luminance weights. Display PNGs and inverse-tonemapped estimates cannot establish these values.

NumPy is required only for arrays and the synthetic tests. Always retest the original scene before accepting a fix.
