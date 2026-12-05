# GI5 bottleneck investigation — 2026-12-05

Baseline: `5ef166e` (`feat(render): add GI5 world-space irradiance probes`).
User requests optimization, starting with bottleneck diagnosis. Path tracing
remains disabled throughout. Unrelated Live2D edits are preserved.

## Boundary and evidence policy

Question: which current GPU passes and CPU work dominate the settled GI5 tier,
and does Cornell's area-light source hide a different Sponza bottleneck?
Acceptance for this investigation: rank measured costs, attribute area-query
cost with matched controls, separate CPU recording from GPU/pacing waits,
inspect the responsible source, and restore the supported quality settings.
No rendering-source change or optimization claim is made from profiling alone.

Reused owners: RuntimePerformanceStats/RenderProfile graph timestamps,
DeferredLightingPass's area-query selection, ScreenSpaceGiPass and
ScreenProbeGatherPass tracing/acceptance, WorldIrradiancePass's independent
world producer, existing scene/AS cache and the Runtime command transport.
No new rendering abstraction, dependency or resource lifetime is introduced.
The only tracked changes are this factual journal and its roadmap link.

Rebuilt `cmake --build build --config RelWithDebInfo --target KimPeanutEngine
-- /m:1` successfully (`build/gi5-profile-rel-build.log`) before restarting the
matching executable. Vulkan, RTX 4070 Laptop GPU/driver 617.42, normal optimized
validation state; this is not Debug validation or a new correctness acceptance.
No builds/tests run during sampling. MCP launches and controls the visible GUI
on desktop Default, and captures semantic diagnostics. Foreground is reported
only when verified; not-minimized background windows remain valid.

MCP has no continuous paired sampler. The bounded build-only sampler
`build/gi5_bottleneck_profile.py` reuses RuntimeClient from
`tools/validation/r6/runtime_replay.py` over loopback 127.0.0.1:37489, with MCP
detached during collection. It collects 120 distinct completed GPU observations
after 120 GPU-frame warm-up per condition, checks matching camera before/after,
1201×685 extent, PT off, queries/TAA as requested, world active and all 12,288
probes attempted, stable world reset count/residency/graph, complete GPU coverage
and no required failure. Observations are sparse, not necessarily consecutive.
Three Cornell query-on/query-off pairs isolate the high-cost source branch;
three Sponza query-on windows check the ordinary textured scene.

The first two collection attempts were rejected after window minimization;
one final restore command timed out while rendering was paused. No interrupted
sample is used. After the user agreed to keep the window visible, the three
Cornell pairs completed; the sampler restores area queries in its finalizer.
Disabling queries selects a different direct-light/shadow approximation. It is
an attribution control, never a proposed quality-preserving optimization.

## Cornell: confirmed source-lighting bottleneck

Fixture `level/gi2_cornell.level`, root `pipeline/gi5_cornell.renderpipeline`,
camera (0,2.65,5.5), pitch/roll 0, yaw 270, FOV 52. TAA on, screen 256 directions
per 16×16 tile, 16 fallback rays, 512×128 world rays/frame, finite-area direct
queries on for the production condition. The area source uses deterministic
8×8 emitter quadrature, up to 64 visibility queries per eligible pixel/light.

| Pair | Queries on GPU p50/p95 ms | Queries off GPU p50/p95 ms |
| --- | --- | --- |
| 1 | 7.084144 /7.4367008 | 3.700240 /3.7570656 |
| 2 | 7.088400 /7.5485152 | 3.689904 /3.7708864 |
| 3 | 7.092512 /7.5719808 | 3.697936 /3.7673808 |

The source pass itself falls from 3.429–3.439 ms to .059392 ms. The graph median
falls 3.384–3.398 ms; these are paired differences of window percentiles, not a
per-frame difference distribution. Other group medians stay close: masked SSGI
1.400–1.406 ms, screen-probe tracing .6195–.6200 ms, other screen-probe work
.3308 ms, world passes .3461–.3471 ms, reconstruction .3482–.3492 ms, Hi-Z
.0604 ms. Groups sum per observation before taking their percentiles.

Source: `asset/shader/deferred_lighting.frag:466` contains the 8×8 loop;
`DeferredLightingPass::RecordLighting` reports 64 area-shadow samples. Every
eligible emitter sample includes a point visibility query and BRDF evaluation.
The .059 ms control removes both area integration and its query branch, so it
does not isolate hardware ray traversal alone from the associated shading.

Cornell CPU recording p50 .815/.9095/.8496 ms across production windows.
First-window graph execution p50 .7061 ms, RT-scene preparation .0017 ms,
descriptor allocation .0055 ms, descriptor updates .00625 ms, pipeline validation
.0035 ms, fence wait .0034 ms. Settled BLAS/TLAS builds and packed/uploaded table
record counts are zero. The editor-composite CPU pass is separately about
1.09 ms in that window. CPU total includes presentation and editor work; it
must not be interpreted as pure GI algorithm cost. Pacing is about 7.17 ms,
also not GI computation. No measured descriptor-validation or AS-build
bottleneck is established for this static fixture.

Semantic acceptance-mask/depth captures are
`save/screenshots/validation/gi5-profile-cornell-settled-*.png`. Offline PNG
thresholding estimates 96.1% acceptance on visible geometry (55.2% screen
geometry coverage). This is one upsampled diagnostic snapshot, not a GPU
counter or temporal acceptance measurement. Fallback traversal is still
significant despite high reuse; do not remove identity/depth guards to inflate
acceptance. Shader work is bounded screen marching, 16 cosine-weighted rays
per rejected receiver (`screen_space_gi.frag:267` onward); probe tracing shares
the marcher, at 256 directions per anchor. Divergence and iteration count are
plausible explanations, not measured hardware-counter conclusions.

## Sponza: screen fallback dominates the GI work

Fixture `level/sponza.level`, root `pipeline/gi5.renderpipeline`, camera actor 3
at (10.80743,1.59222,0), pitch/roll 0, yaw 180, authored FOV. Other conditions
match the production Cornell tier. Three native lights, zero area lights,
469,882,996 texture-resident bytes. Inspected the final textured scene capture;
original cloth/stone/foliage remain resident. All windows pass camera,
residency, world/history and GPU coverage guards.

| Window | Graph GPU p50/p95 ms | Masked SSGI p50 ms | Probe trace p50 ms | World group p50 ms |
| --- | --- | --- | --- | --- |
| 1 | 10.030400 /10.5287024 | 3.929088 | .905216 | .466416 |
| 2 | 10.138240 /10.6569296 | 3.950080 | .912384 | .466432 |
| 3 | 10.193280 /10.5770944 | 3.948032 | .910336 | .474608 |

Direct-source p50 is .3635–.3645 ms. G-buffer is the second largest individual
GPU pass, 2.592016 ms in window 1; that is primary visibility, not GI transport.
Screen-probe trace plus masked fallback consume about 4.84–4.86 ms of the
10.03–10.19 ms graph median. World work is under .48 ms, including independent
tracing, both atlas updates and the receiver query. The largest world pass is
distance convolution (.244736 ms in window 1); optimizing the world ray count
alone cannot recover the main cost.

Sponza CPU-record p50 is 1.254/1.232/1.237 ms. In window 1, CPU-total p50
10.1165 ms includes a **7.1879 ms fence wait**; graph execution is 1.07955 ms,
RT-scene preparation .0028 ms, descriptor allocation .0058 ms, descriptor
updates/pipeline validation each .0094 ms. Editor-composite CPU p50 is
1.22825 ms, G-buffer recording .38155 ms, world trace recording .0601 ms.
CPU waits strongly support GPU backpressure here, not an expensive per-frame
AS rebuild: BLAS/TLAS builds and packed/uploaded table counts are all zero.
Never remove fences or disable validation to disguise this wait.

The Sponza acceptance-mask diagnostic estimates only **30.2%** probe reuse on
visible geometry, leaving about **69.8%** for the 16-ray fallback. The snapshot
uses semantic PNG mask/depth views, thresholded after upsampling; it is not
a GPU invocation counter. Compared with Cornell's 96.1% reuse, the detailed
geometry/material identities and anchor compatibility checks expose much more
fallback work. The common marcher is therefore the general-scene first target,
while the 64-sample area-light source is a separate Cornell-specific target.

Raw files: `build/gi5-profile-cornell-{queries,no_queries}-{1,2,3}.json` and
`build/gi5-profile-sponza-queries-{1,2,3}.json`, 120 samples/window. Source commit
and complete poses/counters/actual modes are embedded. Cornell query-on GPU
frame ranges: 17755–19136, 21000–22602, 24302–25702; query-off: 19295–20845,
22761–24144, 25856–27302. Sponza: 12114–13477, 13630–15005, 15161–16524.
Group costs are summed within each completed observation before percentiles.
The comparison figure `save/screenshots/validation/gi5-bottleneck-breakdown.png`
uses means so stacked categories add exactly; it does not sum pass p95 values.
Build-only summary/plot script and raw measurements remain ignored.

## Source-backed next-step boundary

No production optimization was implemented in this investigation. First targets:

1. **Shared screen-space marcher and fallback dispatch:** keep the current
   256/16 sample budgets and geometric rejection rules initially. Investigate
   redundant reconstruction/interval work and fallback traversal locality before
   reducing ray counts. Use existing ray-boundary/trace and GI numerical tests,
   fixed-sequence image comparisons, motion checks and matched GPU windows.
   Do not relax object identity, depth or facing tests merely to raise acceptance.
2. **Area-light visibility:** the 8×8 deterministic loop is intentionally stable
   but expensive. A lower-ray estimator requires dedicated shadow reconstruction
   and rejection of stale visibility; GI's indirect history does not filter the
   direct beauty/source shadows. Simply lowering 64 to 4 is a quality tradeoff,
   not an accepted optimization. Both beauty and diffuse-source lighting must
   consume consistent reconstructed visibility.
3. **World updates/descriptor micro-optimizations:** lower priority at measured
   costs. Preserve submitted-only schedule progress and dirty-response bounds.
   Static timings say nothing about continuous dirty geometry or light changes.

Reference discovery, read-only: NVIDIA-RTX/NRD and NRD-Sample were found; a
Falcor repository was found, but targeted stochastic-shadow source search found
no match and no Falcor implementation claim is made. Inspected actual NRD
`SIGMA_Common.hlsli` and `SIGMA_TemporalStabilization.cs.hlsl` plus README at
commit `5a28bc77a81d47915c87a6e883559926730733ab`.
[SIGMA source](https://github.com/NVIDIA-RTX/NRD/blob/5a28bc77a81d47915c87a6e883559926730733ab/Shaders/SIGMA_TemporalStabilization.cs.hlsl)
uses tile early-outs, reprojected history, geometry-based history weights,
neighborhood clamping and penumbra/motion-aware confidence. The
[README](https://github.com/NVIDIA-RTX/NRD/blob/5a28bc77a81d47915c87a6e883559926730733ab/README.md)
describes per-light shadow denoising and normal/depth/motion guides. This is
evidence for separating visibility generation from reconstruction, not a
proposal to import its SDK/native integration or quote its hardware timings as
ours. Current common RHI has raster and ray dispatch, but no general compute
dispatch; a complete NRD integration is a different scope. A local shadow
owner should retain histories/resources while lighting consumes visibility.
No SDK source was copied and no dependency was added.

## Completion and limitations

Bottleneck diagnosis is complete for the measured static 1201×685 tier.
Only this journal and the roadmap link changed; source/pipelines and sample
budgets remain as committed. Ownership/lifetime impact: none. No new unit tests
or Debug correctness run were required because no runtime code changed; the
rebuild and optimized samples validate the profiling artifact and conditions.
Full CTest was skipped as unrelated. No 1080p, moving-camera/dirty-scene or
vendor hardware-counter capture was performed, so cache/bandwidth/occupancy
explanations remain hypotheses and no optimization speedup is claimed.
Final runtime is textured Sponza, PT disabled, queries/TAA enabled, world tracing
active, valid GI history and no required failure. Rendering/control/captures use
MCP except the stated bounded continuous-sampling fallback. Unrelated Live2D
changes remain untouched; no commit was requested for this investigation.
