# Lightweight many-light rendering

**Proposed · Render · 2026-12-12**
[Roadmap](../TODO.md#many-light-rendering) · [Experiments and acceptance](../../../.spec/specs/render-many-lights.md) · [RG6](../render_graph/.plan/RG6.md)

## Decision

Keep the existing cluster grid. Change how the deferred shader spends work
inside a crowded cell. Target **1,000 moving local lights** on opaque
surfaces, including a separate Vulkan point-shadow workload. A thousand
small lights spread across rooms and a thousand lights illuminating the
same wall pose different problems. Measure both. Start with the static
[Candle Dungeon](../../../asset/level/candle_dungeon.level). Motion is a
separate stress variant. [Baseline and harness checks](../../../.spec/journal/2026-12-12-render-many-lights.md)
record the current behavior.

Start with a shader variant in one opt-in raster pipeline. Small lists stay
exact. A dense pixel evaluates one important local light exactly, then
estimates the rest from two independent samples. Limit candidate selection
as well as shadow rays. The first experiment needs no additional fullscreen
pass, compute API, per-pixel reservoir texture or dedicated thread.

```text
LightWorld → packed lights → RG6 grid and optional sampling metadata
                                       │
G-buffer → deferred lighting ───────────┤
             ├─ globals                 → exact existing evaluation
             ├─ sparse local cell       → exact existing loop
             ├─ dense local cell        → one exact + two sampled contributions
             └─ unsafe or unsupported   → exact recovery path
                         ↓
          combine direct light, environment and emission once
                         ↓
                  existing HDR consumers
```

## Where the work goes today

| Boundary | Current behavior | Design consequence |
| --- | --- | --- |
| [Packing](../../../engine/runtime/render/light/light_gpu_data.cpp) and [cluster ABI](../../../engine/runtime/render/light/clustered_lighting.h) | 1,024 total records including globals and valid disabled records. Binding 4 holds a 192-byte header, 96-byte records and index words. | Fit the first benchmark inside the limit. Compare identical admitted lights and reject omissions. |
| [CPU assignment](../../../engine/runtime/render/light/clustered_lighting.cpp) | Defaults are 64 px tiles, 16 slices, 128 locals per cell, 1,048,576 indices. Directionals and rectangular emitters are global. Overfull cells lose their local list. | Capture dense-cell metadata before overflow. Track the fraction of visible pixels affected. |
| [Deferred pass](../../../engine/runtime/render/passes/deferred_lighting_pass.cpp) | Camera or packed record changes invalidate CPU reuse. The frame uploads the payload even on a cache hit. | Measure collection, rebuild, packing and upload separately during motion. |
| [Deferred GLSL](../../../asset/shader/deferred_lighting.frag) | Each pixel visits every listed light. The overflow sentinel switches to the full admitted list. Ray-query mode tests ordinary points and directionals. Spots use the scheduled map. | Bound expensive lighting and visibility inside dense cells. Preserve the existing visibility rules in both arms. |

The [earlier Sponza measurement](../../../.spec/journal/2026-12-04-render-graph-rg6.md)
reduced median GPU lighting time from 2.264 to 0.813 ms for 259 lights on
a stationary 1201 × 685 view with ray-query shadows off. The comparison to
beat is current clustered lighting. Re-establish that baseline on this branch.

## ML0 — Measure before choosing the bottleneck

Extend the existing [lighting metrics](../../../engine/runtime/render/deferred_renderer.cpp)
with raw per-cell counts before truncation and a diagnostic view of the
actual mode selected at each foreground pixel. Aggregate visible fractions
for exact, sampled, overflow and recovery paths. Separate accepted light
count from pixel overlap, BRDF evaluations and visibility queries. Counters
requiring extra outputs or readback run outside timing windows.

If spread lights already have short lists but moving frames stall in CPU
assignment, first tighten CPU binning or separate cached membership from
photometric updates. If shadow-map generation dominates, investigate
shadow scheduling. Sampling receivers cannot save those draws. Continue to
ML1 for workloads where dense shading or queries dominate.

## ML1 — Preserve a usable sampling domain

Extend `ClusteredLighting::Prepare` and `BuildClusteredLighting` under a
separate, versioned opt-in layout. Keep RG6 v2 intact as the default and
oracle. Reuse the light records, grid projection, cell AABBs, slice-local
lists and frame-owned storage upload. A proposed v3 tail in binding 4 adds
two words per cell (true local count and primary record index), plus
offset/count pairs and local indices for each depth slice. Validate version,
ranges, alignment and descriptor size before publication. Use a matching
prepared shader variant. Never reinterpret a v2 sentinel as an index.

- **0–32 locals.** Shade the complete list exactly. If list space ran out,
  use the existing exact recovery. Prioritize sparse lists if measurements
  show budget pressure.
- **33 or more locals.** Choose one primary from the complete cell vector
  before overflow. Start with luminance × intensity × range attenuation at
  the nearest point of the cell AABB. Reuse intersection distance and a
  deterministic tie break. This ranking controls variance only. It can
  overrate occluded lights and narrow spot cones.
- **Dense overflow.** Use the slice's conservative local list when the cell
  list was discarded. Every possible contributor remains selectable.
  Score range and cone misses as zero. Count this mode separately because
  loose slices can produce poor samples. If quality fails, test tighter
  coarse XY bins before increasing rays everywhere.
- **Invalid domain, disabled grid, unsupported combination or allocation
  failure.** Recover through the exact pipeline with the same admitted
  records. If even the minimal upload fails, reject recording. Report the
  effective mode and reason. Never drop the tail or count fallback as a win.

At 1080p the default grid has 8,160 cells. The extra words above cost at
most 130,944 bytes for 16 slices and 1,024 local records, before padding.
This excludes the existing prefix, lists, per-frame copies and CPU scratch.
The current 32,768-cell limit still applies. A 4096 × 2160 default grid
exceeds it and must exercise recovery.

## ML2 — Sample local direct light in the existing pass

Add one opt-in selection to the [lighting fragment](../../../asset/pipeline/features/lighting/lighting.renderpipeline)
and [native contract](../../../engine/runtime/render/render_pass_declaration.cpp).
Keep the default root, GI variants and PT unchanged. Reuse the same GLSL
function for exact and selected local evaluation so range, cone, material,
normal, GGX and shadow semantics cannot drift. Test forced-exact parity
before enabling randomness.

Proposed starting values are a dense threshold of 32, **K = 2** independent
reservoirs, **M = 8** cheap draws per reservoir and one primary. Each
reservoir lives only in shader registers for the current fragment. The
following estimates the RGB sum of the other locals.

```text
domain = complete cell list or conservative slice list
q = 1 / domain.size
for each of K reservoirs:
    W = 0
    repeat M times:
        i = uniform draw with replacement from domain
        g = zero for primary or definite misses, else cheap importance(i, pixel)
        w = g / q
        W += w
        if w > 0 and random() * W < w: retain i and g
    estimate = 0 if W == 0 else (W / M) * exactVisibleRGB(retained) / retained_g
localRGB = exactVisibleRGB(primary) + mean(K estimates)
```

Use independent draws keyed by pixel, submitted sample phase, reservoir
and draw. Allow a fixed seed for the lab. Start importance with incident
luminance × range/cone attenuation × positive N·L. Ensure positive finite
weight wherever the remaining RGB contribution can be nonzero, including
glossy surfaces. Evaluate exact visibility only for retained samples and
the primary. Count all M draws, including zeros. Occlusion contributes zero
without retry. Repeated winners retain their statistical weight even if
their evaluation is shared. Do not clamp the raw estimator to hide bias.

The conditional selection probability is `w / W`, which cancels the proxy
in expectation. The exact primary removes one high-energy source of
variance. Sixteen uniform draws alone would miss any particular light in a
1,000-entry list about 98.4% of the time. A second strong light, a narrow
specular lobe or a hidden primary can still cause noise. Test these explicitly.

The proposed dense budget is 16 cheap scores and **at most three full local
evaluations and three local point-shadow queries per shaded pixel**. At
1080p this still permits 6.22 million local queries. Sweep K = 1, 2, 4 and
M = 4, 8 against quality and time. Globals, exact cells, fallback, shadow-map
rendering, TLAS work and CPU assignment remain separate costs.

## ML3 — Recover quality only where needed

Evaluate raw linear output first, then the existing TAA path on and off.
If quality fails, distinguish proposal misses from history errors. Fix poor
selection before adding filtering. Test a small, energy-weighted proposal
mixed with a known uniform probability for rare lights. Update `q` to the
actual mixture probability. Reject any approach requiring a full per-pixel
scan just to select samples.

Only if residual noise justifies the bandwidth, isolate the sampled local
term in a graph attachment, reproject and filter that term, then add it
once to exact lighting. Use depth, normals, motion, surface identity,
roughness and local lighting changes to reject stale history. Invalidate on
camera cuts, resize, pipeline changes and discontinuities. Preserve exact
directionals, primary, environment and emission. Test disocclusion and
bright light removal with TAA enabled to catch double filtering.

Render owns the history pair and advances phase and history only on
accepted submission, following [TemporalAaPass](../../../engine/runtime/render/passes/temporal_aa_pass.h).
Declare all reads and writes in the graph. A pair of RGBA16F images alone
costs 31.6 MiB at 1080p. Budget metadata and transient traffic too.
If visibility guiding becomes necessary, retain a short per-tile list of
recently visible lights with fresh exploration, keyed by scene epoch and
`LightHandle` generation. Packed array indices are frame-local.

### Candle Dungeon follow-up

The [isolation capture](../../../.spec/journal/2026-12-13-dungeon-shimmer.md)
held lighting and camera settings across particle controls. With particles
absent, exact local lighting lowered fixed-camera temporal RMS from 6.13 to
1.15 RGB codes and three-pose residual variation from 11.38 to 1.94. This
isolates the sampled lighting path. The relative impact of candidate changes,
visibility outcomes and TAA still needs measurement.

1. **Split the controls in Shader Lab.** Let validation hold or sweep the
   submitted Many Lights phase while the projection jitter and TAA policy
   continue as configured. Compare fixed and advancing lighting phases with
   the same projection sequence, then repeat the advancing phase on a fixed
   projection without TAA. Use a raw linear receiver crop before resolve and
   the final `scene_color` sequence. Keep the shadow mode identical across
   comparisons. If raw noise concentrates at occluded receivers, add a small
   known-visibility HDR case and count selected rays that return no light.
   Reuse `DeferredLightingPass`'s phase and advance it on accepted frames.
2. **Test a receiver-aware second exact light.** In ranked dense cells,
   choose it from the eight promoted entries already scored by the shader.
   Keep the existing primary and choose the highest-scoring other entry by
   a deterministic receiver score. Exclude both exact lights from the reservoir
   and combine the existing residual strata into one weighted reservoir. Its contribution
   remains `sum(proposal weights) / selected score × visible RGB`. Retain the
   inverse-inclusion weights and sampling support for every remaining light.
   Compare this `2 exact + 1 sampled` variant against `1 exact + 2 sampled`
   with 16 scores and at most three full evaluations and point queries in
   both. Try an occluded runner-up and a glossy highlight before considering
   use in the dungeon. If the diagnostic instead points to random sequence
   quality, test a decorrelated low-discrepancy sequence for the two existing
   reservoir choices with the proposal and budget fixed. Test changes separately.
3. **Reconstruct only the residual if sampling changes miss the gate.**
   Follow the ML3 graph design above. Reproject and filter the stochastic
   local direct-light term before composing it with exact lighting. Reject
   history on disocclusion, invalid surface identity and lighting changes.
   Compare exact, unfiltered sampled and reconstructed outputs on the same
   continuous walk, including a newly revealed light and a light removal.

`sample_local` and the existing RG6 promoted prefix own the first sampler
experiment. The unranked overflow slice continues to use the existing domain
and estimator. The phase control and sampler A/B fit the current Render
boundary and need no additional GPU pass, history buffer or RHI contract.
The [ML3 acceptance](../../../.spec/specs/render-many-lights.md#candle-dungeon-shimmer-gate)
sets the decision point for adding reconstruction.

For stationary noise, Candle Dungeon enables `full_stationary_history` in
its TAA resolve. This uses the accepted stationary sample count without the
scene's moving-history scale. The user's TAA weight and existing history
invalidation still apply. Keep the moving-history scale at 0.8 while the
separate motion quality gate remains open.

## ML4 — Integration and boundaries

- **First target.** Vulkan opaque raster point and spot lights. Validate both
  raster shadows and existing point ray queries. OpenGL retains exact RG6
  until the portable raster variant passes its own gates. Render owns sampling
  policy. Asset/Resource prepare programs. Graphics owns buffers, descriptors,
  synchronization and retirement. No public RHI expansion in ML1–ML2.
- **Shadow scope.** [ShadowPass](../../../engine/runtime/render/passes/shadow_pass.cpp)
  schedules one map per supported kind. The ray-query path handles ordinary
  points independently of that map assignment. A thousand individually
  shadowed spots would need a separate visibility design.
- **Later consumers.** GI must preserve diffuse source, fallback and emission
  exactly once and pass light-change tests before opting in. Rectangles stay
  global. Their ray-query path can use 8 × 8 quadrature and the existing
  [area reconstruction](../../../engine/runtime/render/passes/area_shadow_pass.cpp)
  has a separate admission limit. Test that workload separately. Transparency,
  volumetrics, PT and raising the record ceiling are outside this pilot.

## References and choices

- Epic's [MegaLights documentation](https://dev.epicgames.com/documentation/unreal-engine/megalights-in-unreal-engine)
  and [SIGGRAPH 2025 presentation](https://advances.realtimerendering.com/s2025/content/MegaLights_Stochastic_Direct_Lighting_2025.pdf)
  describe sample budgets, visible-light guidance, visibility and denoising.
  Adopt bounded visibility and keep exploring previously hidden lights.
  In the Candle Dungeon follow-up, use the distinction between per-receiver
  importance and expensive visibility to test the existing ranked prefix
  before adding a temporal visibility list. Defer reconstruction until the
  sampler is measured.
- Filament's [Froxelizer.h](https://github.com/google/filament/blob/863e7d72420e99f4efbed8cafa6a343f3407018d/filament/src/Froxelizer.h)
  separates preparation, light assignment and GPU commit. Keep the existing
  RG6 owner and upload boundary. Its packed limits are specific to Filament.
- NVIDIA RTXDI's [InitialSampling.hlsli](https://github.com/NVIDIA-RTX/RTXDI-Library/blob/b67f61cd0bfa6792acbf5429bb29a68ee5cdd808/Include/Rtxdi/DI/InitialSampling.hlsli)
  and [Reservoir.hlsli](https://github.com/NVIDIA-RTX/RTXDI-Library/blob/b67f61cd0bfa6792acbf5429bb29a68ee5cdd808/Include/Rtxdi/DI/Reservoir.hlsli)
  separate drawing candidates, accumulating weighted samples and normalizing
  the estimate. Use that distinction for independent per-pixel sampling.
  No SDK dependency or cross-frame reservoir reuse is planned.
