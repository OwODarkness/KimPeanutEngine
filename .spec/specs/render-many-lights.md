# Many-light rendering acceptance

**In progress · 2026-12-12 · Render**

[Parent roadmap](../../docs/render/TODO.md#many-light-rendering) ·
[Design](../../docs/render/.plan/many-lights.md) ·
[RG6 baseline](../../docs/render/render_graph/.plan/RG6.md)

## Objective and invariants

Reduce the cost of dense local direct lighting for 1,000 point or spot
lights on opaque surfaces. Compare against exact clustered RG6 on the same
build, backend, admitted records, visibility mode and frames. All limits
below are proposed. Freeze thresholds, masks and seeds before trials.

Reuse Render's cluster builder for conservative candidates, DeferredLightingPass
for shading and FrameContext for fence-safe uploads. Graphics retains GPU
ownership. Keep globals exact, the existing default path selectable and the
1,024-record limit explicit. Report any omission. Exclude PT, GI sampling,
transparency, volumetrics and a new shadow atlas from this experiment.

## Proposed fixture sequence

1. **Candle Dungeon** comes first. The [level](../../asset/level/candle_dungeon.level)
   has a single vaulted nave with 1,000 static candle point lights and one
   global directional moon. Require 1,001 admitted lights. The
   [generator](../../tools/validation/many_lights/prepare_dungeon.py) places
   emissive flames separately. Start at the authored `crypt_view` camera
   (0, 1.68, 11.9), yaw −90°, FOV 59°. Hold exposure fixed and inspect
   chandelier highlights, stone piers and the recessed portcullis.
2. **Motion and shadows.** Replay a seeded path with static candles, then
   animate 1,000 local sources in a separate stress variant with a fixed
   camera. Combine both motions, cut the camera and extinguish a bright row.
   Run raster and Vulkan point ray-query workloads separately.
3. **Overlap and overflow.** Sweep 0, 8, 9, 32, 33, 127, 128, 129 and 1,000
   overlapping locals on one receiver. Include two dominant lights, an
   occluded primary, a narrow spot and a dim glossy highlight. Force index
   exhaustion, 1,024 and 1,025 total records and an invalid grid.
4. **Sponza.** Preserve the three original lights, camera and materials.
   Add 750 points and 250 spots for 1,003 records in spread and dense
   layouts. Retain `level/rg6_sponza_lights.level` as the 259-light control.

## Stage gates

- [ ] **ML0.** Capture the exact baseline first. Record collection, packing,
  assignment, upload, storage, shadow generation and lighting costs. Measure
  visible foreground coverage by mode and overflow separately from raw cell
  counts. Continue to sampling where receiver shading or visibility dominates.
- [ ] **ML1.** Check conservative coverage against exhaustive CPU tests across
  projection, jitter, resize, movement and both budgets. Recover exact lighting
  on unsupported input or storage failure. Reject a failed minimum upload.
  Confirm a clear omission count at 1,025. Require zero omissions in comparisons.
- [ ] **ML2.** Verify forced-exact parity first. For the proposed K=2, M=8
  dense path, verify 16 candidate draws, at most three full local evaluations
  and at most three local point queries per pixel. Test primary exclusion,
  repeated winners, zero weights, blocked samples and overflow slice coverage.
- [ ] **ML3.** Compare raw and reconstructed results with TAA off and on.
  Add history only if measured noise requires it. Reject stale history on
  cuts, resize and light removal. Rejected submissions must preserve phase
  and history. Account for all persistent and transient allocations.
- [ ] **ML4.** Recheck the original dungeon and Sponza, including motion,
  pipeline rollback, resize and normal close. Keep OpenGL on exact RG6
  until its own candidate passes. Report results per workload and API.

## Proposed numerical acceptance

- **Exact.** With TAA off require identical base color and at most one
  8-bit code of final RGB error against same-API RG6, including recovery.
- **Energy.** In a small native linear HDR test, average raw local RGB over
  256 fixed seeds. Require finite output, zero contribution for blocked or
  disabled-only cases and ≤2% relative error in mean luminance per lit region.
- **Image.** On settled frames, require p95 absolute final RGB error ≤8/255
  on foreground and each protected region. Include highlights, shadow edges
  and dark receivers. Report maxima, worst crops and any missing coverage.
- **Motion.** Across 120 matched frames, require p95 absolute error between
  candidate and reference consecutive-frame RGB changes ≤5/255 in each
  region. Inspect disocclusions separately. After light removal require the
  affected region to meet the image gate within three accepted frames.
- **Cost.** Target ≥25% lower median lighting GPU time including new selection,
  reconstruction and composite work on dense static and moving runs. Require
  every paired saving to exceed the largest absolute RG6 repeat spread.
  Limit sparse lighting and overall frame p95 regressions to the greater of
  5% or 0.1 ms each. Report CPU rebuild tails, VRAM and pacing separately.

### Candle Dungeon shimmer gate

Repeat the [fixed-camera and stepped isolation](../journal/2026-12-13-dungeon-shimmer.md)
on the same build, then replay the 120-frame walk. Use the current sampled
path and same-build exact clustered lighting as the two references. Match
TAA phase, pose, exposure, resolution and shadow mode. Isolate with flames
held off, then repeat the final comparison with live flames. Use the
[Shader Lab temporal analyzer](../../tools/validation/shader_lab/README.md#temporal-noise-and-shimmer)
for fixed-camera RMS and same-pose residuals.

- Require at least 50% less full-frame temporal RMS than the reproduced sampled
  baseline at rest and across the matched camera walk. Check the chandeliers,
  candle rows and piers for local regressions. Keep the existing HDR energy,
  image, per-region motion and light-removal gates above.
- Keep the dense budget at 16 scores, at most three local BRDF evaluations and
  at most three local point queries. Time the whole candidate, including
  reconstruction if added, against the existing cost gate. Report the cost
  delta against the current sampled path as well as exact clustered lighting.

## Validation plan

Use [Level 3](../../docs/validation_matrix.md) for implementation. Preview
focused CTest names with `ctest -N`. Extend `ClusteredLightingTest` and
`DeferredLightingPassTest` in `RenderSystemTest`, plus `PipelineCompilerTest`
for graph changes. Extend `ShaderLabGpuTest` with a point/spot HDR case.
[Shader Lab](../../docs/render/AGENTS.md#shader-lab-workflow) currently
freezes SSAO only. Use controlled live scenes for integration.

Check Debug Vulkan with validation and the OpenGL fallback through engine
MCP. For timing rebuild RelWithDebInfo at 1920 × 1080, settle residency and
measure RG6 repeats followed by three paired windows in AB, BA, AB order.
Use ≥180 warm frames and 120 distinct completed frames per arm. Match motion
by simulation step. Exclude captures, diagnostic counters, builds and tests.
Record revision, device, driver, effective RT state, camera, seed and settings.
Missing samples, excessive noise or failed quality gates preclude acceptance.
