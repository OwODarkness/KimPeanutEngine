# Candle Dungeon temporal noise

Measure whether the flicker persists when candle particles are absent, then
isolate Many Lights sampling. Shader Lab's `particles.candle` tests individual
shader inputs. Its native replay path targets SSAO and the GI isolation tool
consumes a linear plane at one pose. The conveyor validators use settled
same-pose references but require the conveyor's camera and object metadata.
Reuse the MCP `scene_color` capture path and the same-pose reference method in
an offline Shader Lab tool that accepts ordered PNGs. The tool owns the sample
arrays for one analysis. Its tests cover a local control, camera-motion
cancellation and mismatched inputs.

## Fixed-camera isolation

`04ad9e10` with a dirty working tree. Existing MSVC Debug executable SHA-256
`c946735cf5f31ad4a160ca5c9192b91410b6840bf0983c2210cb3305684e470f`.
Vulkan with validation, Default desktop, 1275 × 824, fully resident textures,
TAA and local ray-query shadows active, path tracing off. The authored camera
is at (0, 1.68, 11.9), yaw −90°, vertical field of view 59°. All arms admit
1,001 lights. The no-flame fixture removes only the 1,000 particle-emitter
objects. The exact control sets the dungeon root's `many_lights` parameter
to zero while using the same no-flame fixture and shadow path.

| Captures | Frame IDs | Visible particle instances | Full-frame temporal RMS | Pixel RMS p95 |
| --- | --- | ---: | ---: | ---: |
| Sampled lighting, flames on | 216, 220, 224, 228, 232, 236 | 27,300 | 5.87 | 12.36 |
| Sampled lighting, flames off | 251, 256, 261, 266, 270, 275 | 0 | 6.13 | 12.79 |
| Exact lighting, flames off | 98, 103, 108, 113, 118, 124 | 0 | 1.15 | 2.08 |

Values are RGB display codes. The exact control reduces whole-frame temporal
RMS by 81%. The shared-scale heatmap shows broad changes along the aisle
and on the chandeliers in the sampled control. The exact control leaves
mostly edges and the rose window. Frame intervals are close and jitter
phases are unsynchronized between processes. This is a quality diagnostic
from six captures per arm.

## Camera steps

The camera follows three (X, Z, yaw) poses at Y 1.68 m. The poses are
(0.25, 11.45, −87°), (0.55, 11.00, −84°) and (0.85, 10.55, −81°).
The stepped captures are four or five frames after the pose becomes observable
in Runtime stats. The paired references settle for 36 frames at each pose.
Flames are absent in both arms. Sampled captures are frames 101, 110 and 119
with references 160, 201 and 242. Exact captures are 209, 219 and 228 with
references 269, 311 and 353.

The RMS of changes in the same-pose residual is 11.38 RGB codes with sampled
lighting and 1.94 with exact lighting. RMS error against the settled image at
each pose is 8.03 versus 1.39. This checks stepped motion with three poses.
Continuous motion and rendering cost remain unmeasured in this investigation.

Captures and heatmaps are under `save/screenshots/validation/` with prefix
`dungeon-shimmer-22684-`. The offline comparisons use
`tools/validation/shader_lab/temporal_noise.py` with `--frames`, `--control`
and `--heatmap`. The stepped comparison also passes `--references` and
`--control-references`. The three Python unit cases, Ruff and whitespace
checks pass. The temporary validation level and exact graph were removed.

## Bounded sampler implementation

The phase policy belongs to `DeferredLightingPass`, which already commits
the sampling clock after a successful submission. The new graph parameters
control that clock and the shader's ranked-cell selection independently.
The second exact light uses the eight candidates promoted by the existing
cluster builder. The fragment shader retains the full weighted residual
domain, and unranked overflow cells use their existing estimator. The
implementation reuses the existing lighting uniform row and allocates no
new GPU storage. Shader Lab reports the submitted phase and effective sampler.

Debug Vulkan at 1275 × 824 with the same lights, camera and residency as the
isolation test. Eight captures per arm. The median image p95 is the absolute
RGB error against the median of the same-build exact arm.

| No-flame arm | Temporal RMS | Median image p95 |
| --- | ---: | ---: |
| Production sampler | 6.45 | 5.0 |
| Second exact light | 6.67 | 5.5 |
| Phase held at zero with TAA | 2.26 | 20.5 |
| Advancing phase without TAA | 20.58 | 24.5 |
| Exact clustered lighting | 1.21 | 0.0 |
| Full history weight in the existing TAA pass | 0.76 | 3.5 |

A temporary low-discrepancy reservoir trial measured 5.90 temporal RMS and
was reverted. Full history weight reduced same-pose residual variation on
the three stepped views from 11.10 to 7.43. This missed the 50% motion gate.
The stationary path is independently configurable through
`full_stationary_history` and leaves the existing moving scale in use.
The existing scene signature covers light color, intensity, enabled state
and transforms and clears history on changes.

The Debug Sponza raster smoke completed after allowing more time for CPU
artifact preparation. At full texture residency, captured `base_color`
and `scene_color` with Many Lights inactive. The new 843 × 579 captures and
the prior 1275 × 724 Sponza pair used different viewport extents. A
projection-aligned center comparison after resampling measured mean
absolute differences of 2.38 and 2.94 RGB codes respectively. This is a
visual regression check with a viewport mismatch.

The final Vulkan Debug dungeon graph enables full history weight only in
the existing stationary branch and retains the previous moving weight.
The no-flame frames (138–173, sampled every five frames) measured 0.74
temporal RMS versus 6.45 before the fix. Median image p95 against exact was
3.5 codes. The live-flame frames (96–124, sampled every four frames) measured
0.90 versus 5.92. Both captures used 1275 × 824, 1,001 admitted lights,
local ray queries, TAA and fully resident textures on the Default desktop.
The live scene reported 30,000 particles and the observed candle tick
advanced from 62 to 173. Moving a point light out of range increased the
TAA reset count from three to four with `scene_material_or_lighting_change`.
The temporary comparison assets were removed. Captures use `kp-ml3-1213-`
prefixes. The continuous-motion acceptance run and optimized GPU timing
remain open.

`cmake --build build --config Debug --target KimPeanutEngine RenderPipelineTest RenderSystemTest -- /m:1`
completed. `ctest -N` previewed the focused pipeline, clustered lighting,
Shader Lab metrics, TAA and storage-fallback cases. All 11 passed.
`Native/ShaderLabGpuTest.ManyLightsDenseHdr` passed on Vulkan and OpenGL
with native GPU tests enabled. `glslangValidator -V --target-env vulkan1.2`
compiled both sampled fragment variants. The final dungeon runs had empty
stderr logs. Placement evidence and `git diff --check` passed.

## Chandelier shadow balance

The upper candle sources sit up to 6.63 m above the floor. Their 5.3 m
cutoff let the overhead directional light dominate the wheel silhouette.
The dungeon generator owns the candle placement, point-light range and
moon intensity. Extend the 100 chandelier point lights to 8.5 m and lower
the moon intensity from 0.38 to 0.11. The deferred pass continues to test
visibility from the individual candle positions using the existing ray
budget. There are no new resources or passes.

Optimized Vulkan at 1275 × 824, with the reconstruction preview, resident
textures, 1,001 admitted lights and 30,000 live particles. Compared at the
entrance and at (0.18, 2.70, 5.15), pitch −76°, yaw −90°. In the fixed floor
region inside the nearest wheel silhouette, average display luminance rose
from 16.01 to 19.91. Turning off the chandelier point-light intensities in
the reduced-moon control dropped it to 15.00. Dimming the 24 positive-X
candles on the nearest chandelier reduced luminance by 2.55 codes in one
floor crop and 0.46 in the opposite crop. The control levels kept all flame
emitters active and were removed after capture. Verified the generated
values and checked that the authored level update touched only the 100
ranges and moon intensity. Captures use the `kp-dungeon-chandelier-` prefix.
