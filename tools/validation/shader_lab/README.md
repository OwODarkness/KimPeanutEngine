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

## Candle sessions

Build the matching editor first. Run the commands on the Windows Default
desktop, outside the sandbox, from the repository root. The session uses
the checkout's MCP server, a dedicated port (default 37748) and one owned
window. It checks the requested profile after warm-up and saves the report
under `save/validation/shader_lab/<tag>.json`. Choose new tags for each run.

```powershell
.venv/Scripts/python.exe -B tools/validation/shader_lab/particle_session.py --tag wick-vk
python -B tools/validation/shader_lab/particle_candle.py --prefix save/screenshots/validation/wick-vk
.venv/Scripts/python.exe -B tools/validation/shader_lab/particle_session.py --tag wick-gl --api opengl
python -B tools/validation/shader_lab/particle_candle.py --prefix save/screenshots/validation/wick-gl
.venv/Scripts/python.exe -B tools/validation/shader_lab/particle_session.py --tag hall --dungeon
```

The Debug single-candle session performs a five-step `particles.candle`
shader unit on the production quad and shader pair. The controls check
additive overlap, a warm HDR body, a blue rim, a narrow tip and opaque
occlusion. Check the unit's `passed` field, the motion verdict and the
image verdict independently. Read `verified_at_ready` separately because
dense lighting can take several frames to activate. `complete` means the
session finished acquiring evidence.

### Motion

Before holding any tick, sample the first eligible candle in source
handle order for five seconds. Keep that emitter active. The submitted
tip displacement spans the newest sample to about 85% along the trail.
Size is half-width. Brightness uses the red component of linear emission
before tone mapping. These signals describe the emitter and do not measure
perceived brightness at the screen. On the dungeon profile they describe
one representative source, which can be off camera.

[Motion analysis](particle_motion.py) separates 120 Hz simulation time from
elapsed time between MCP request midpoints. It estimates normalized changes
over 50–150 ms of simulation time. Quiet indoor candle review limits are
artistic targets. Calibrate them separately for a windier effect.

| Signal | Review trigger |
| --- | --- |
| Simulation seconds per wall second | Below 0.8 or above 1.1 |
| Tip speed p95 | Above 1.3 median flame heights per second |
| Lateral reversals | Over 3 per second with a 2.5% height dead band |
| Relative red intensity or width rate p95 | Above 0.6 or 0.85 per second respectively |
| Stillness | Tip speed below 0.06 with both other rates below 0.03 |

Check frame pacing when the clock drifts. Check animation frequencies
and amplitudes when the tip or flicker is fast. Restarts, missing telemetry
or sparse intervals make the result inconclusive. A held flame is excluded
from this experiment. Review actual motion as well as the sampled signals.

### Mesh and particle performance

Rebuild RelWithDebInfo. Use the same Vulkan pipeline, camera, viewport,
light set, TAA and machine conditions. Close other workloads first. Run
each pair serially and reverse order on alternating pairs.

```powershell
$lab = "tools/validation/shader_lab"
$dir = "save/validation/shader_lab"
.venv/Scripts/python.exe -B "$lab/particle_session.py" --tag mesh-a --mesh --samples 300
.venv/Scripts/python.exe -B "$lab/particle_session.py" --tag flame-a --dungeon --samples 300
python -B "$lab/particle_compare.py" --mesh "$dir/mesh-a.json" --particles "$dir/flame-a.json"
```

Pass multiple paths after each comparison flag to measure spread. The mesh
control uses the original static flames and an idle particle pass. The
particle level swaps the static flames for wick meshes and emitters. Compare
total frame time, render CPU time, game tick work and timed GPU scopes.
The particle pass includes packing and recording. Mesh work shares the
G-buffer with scene geometry. Keep those costs distinct.

Sampling starts 120 graph frames after residency and population settle.
Each row is a distinct submitted graph read by MCP. Frames can be skipped.
The CPU frame can lead the graph frame. Each summary uses nearest-rank
percentiles and the comparison reports medians and ranges across runs.
Missing timings or mismatched conditions make the comparison inconclusive.

## Single-candle placement and shape

[particle_candle.py](particle_candle.py) compares five uncropped `scene_color` PNGs from
[particles.level](../../../asset/level/particles.level). Run it offline with NumPy and Pillow.
Keep the authored `candle_view`, viewport, lighting, backend and exposure fixed. Settle
residency, disable temporal effects and record the seed and held ticks. Use a new prefix
for each run. The example below assumes those captures already exist.

```powershell
python -B tools/validation/shader_lab/particle_candle.py --prefix save/screenshots/validation/wick-vk
python -B tools/validation/shader_lab/particle_candle_test.py -v
```

| Suffix | Capture |
| --- | --- |
| `-off.png` | Hold tick zero with static lights present. |
| `-on.png` | Hold a tick after the flame reaches steady emission. |
| `-bend.png` | Hold a different settled tick with visible motion. |
| `-repeat.png` | Restart with the same seed and hold the original on tick. |
| `-hidden.png` | Keep emission active behind opaque geometry with the camera fixed. |

Use `--level path/to/particles.level` for a saved revision of the same fixture. The
current asset root supplies the OBJ. Match both files to the captures. PNGs alone
cannot verify the camera, simulation controls or whether a hidden emitter was active.

- **Placement.** The script interpolates the bent wick centerline from OBJ rings.
  The emitter must be within 0.006 world units of the wick and between 0.018 below
  and 0.004 above its tip. The camera projects the top ring center at the PNG extent.
  A blue base must overlap the projected neighborhood of radius 0.015 world units
  (minimum two pixels). The warm body must reach within twice that radius.
- **Shape and color.** The script subtracts the off image in signed RGB display codes.
  Warm pixels gain at least 64 red and 16 more red than blue. At least a quarter also
  gain 40 green. Blue pixels gain at least 64 blue, 16 more than red and 12 more than
  green. The upper seventh must be narrower than 80% of the median middle-body width.
  The height must span 1.1 to 6 times that width.
- **Motion and controls.** The warm centroid must move at least 0.1% of viewport
  height (minimum 0.5 pixels) and at most half the original body height. Replayed
  RGB must equal on, and hidden must equal off, across the full image.

Exit 0 (`checks_met`) means the fixture met these numerical checks. Exit 1 (`review`)
lists suggested investigations in `issues`. Exit 2 (`inconclusive`) indicates invalid
or missing inputs. Inspect motion, color transitions and contact in the original scene
before judging realism. These display-code checks cannot establish physical radiance.

## Temporal noise and shimmer

Capture an ordered sequence of distinct `scene_color` frames through MCP. Start
after textures and temporal history have settled. For a fixed-camera test, hold
the pose, viewport, exposure, and scene state. For a control, repeat with one
setting changed and match frame count and capture cadence. Record frame IDs
and effective passes from MCP. To isolate moving-camera artifacts, follow the
same route and supply a settled capture at each matching camera pose. Hold
unrelated animation for the motion test.

Run the analysis with Python 3, NumPy, and Pillow.

```powershell
python -B tools/validation/shader_lab/temporal_noise.py `
  --frames on0.png on1.png on2.png --control off0.png off1.png off2.png `
  --heatmap save/screenshots/validation/temporal-comparison.png
```

Use `--region X Y W H` to focus on a surface or silhouette. For a moving
sequence, add `--references` in pose order and `--control-references` for the
control. With references, the tool subtracts the settled image at each pose
before measuring changes between frames. The report includes temporal RMS, the
95th-percentile pixel RMS, and the peak location in RGB display codes. The
heatmap uses a common scale for all panels. Compare the control's residual
variation and its location before attributing flicker to the setting tested.
PNG captures give sampled display-space variation. Capture cadence and
same-pose alignment must be verified from the experiment record.
