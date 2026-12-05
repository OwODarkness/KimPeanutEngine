# GI4 review — 2026-12-05

Baseline: `98c4d5f` (`feat(render): add GI4 screen-probe irradiance gathering`).
Scope: GI4 and its GI0–GI3 source, tracing, temporal, composition and shared RT
dependencies. Unrelated Live2D work excluded. Round 1 findings below describe
the committed baseline; round 2 fixes are in the working tree. [Stage](../.plan/GI4.md),
[roadmap](../TODO.md), [implementation evidence](../../../../.spec/journal/2026-12-05-render-gi4.md).

**Decision: F1–F3 corrected with scoped validation; broader GI4 acceptance remains open.** GI5 remains
the owner of independent off-screen transport; it does not fix these issues
merely by adding another irradiance representation.

## Findings

### F1 — P1, corrected: rigid updates invalidate all temporal irradiance

Locations:
[temporal_irradiance.cpp:36](../../../../engine/runtime/render/gi/temporal_irradiance.cpp#L36),
[temporal_irradiance.h:65](../../../../engine/runtime/render/gi/temporal_irradiance.h#L65),
[render_world.cpp:59](../../../../engine/runtime/render/render_world/render_world.cpp#L59).

Every applied proxy update, including a rigid transform, increments RenderWorld's
single revision. BuildGiSceneRevision includes that revision, and BeginFrame
invalidates the whole GI history whenever it changes. Per-receiver motion,
identity and depth tests therefore cannot retain the history of unaffected
surfaces during continuous object animation: every changed frame starts cold.
This is inherited from GI3 and is a conservative safety policy, but blocks the
planned dynamic-scene quality tier. It does not explain noise in an entirely
static scene or every camera-only artifact.

Confirmed in Debug Vulkan, normal validation enabled, `gi3_motion.level`, GI4,
PT/query shadows/TAA off, fixed camera/light, 1201×685. Camera pose was equal
before/after. Changing only occluder actor 4 gave:

| Action | Completed GPU frame | Global GI reset count |
| --- | ---: | ---: |
| Settled baseline | 323 | 3 |
| Idle control | 358 | 3 |
| Occluder X = .03 | 402 | 4 |
| Occluder X = −.03 | 450 | 5 |
| Occluder X = .06 | 507 | 6 |
| Restore X = 0 | 558 | 7 |

These snapshots are after the update, so history_valid had already returned to
1; the persistent reset counter proves the global invalidation. No required
graph failure occurred. Continuous animation has not been filmed or timed.

Correction boundary: distinguish structural/radiometric invalidation from rigid
updates in the existing scene/revision owners; combine per-receiver history
tests with conservative invalidation for changed indirect visibility. Do not
simply ignore geometry revisions and preserve stale occlusion. GI5's dirty
schedule must not interpret every dynamic transform as a permanently dirty
whole volume with zero confidence.

Exit evidence: animate a separate occluder every accepted frame; verify history
growth on unaffected receivers, prompt lighting response where visibility
changes, and safe reset for structural/material/light changes and rejection.

### F2 — P2, corrected: clamped coverage and known energy can disagree

Location:
[screen_probe_gather.frag:184](../../../../asset/shader/screen_probe_gather.frag#L184).

Gather retains the nonnegative SH-reconstructed known RGB energy, but separately
clamps the reconstructed known coverage to [0,1]. SH9's cosine approximation
has signed weights, so reconstructed coverage can exceed 1 even when all input
coverage values are valid. When it does, the fallback is removed entirely while
known RGB still contains the overshoot. The combined estimate no longer
preserves a constant lighting field as the known/unknown mask changes.

CPU diagnostic mirrors the actual 16×16 oct directions, 8×8 subcell solid-angle
quadrature, phase rotation, seam-aware 3×3 filter, SH basis/bands and gather
clamp. Use receiver normal +Z, unit known radiance wherever observed, and
fallback E = pi (the same constant incoming radiance). Mark directions with
`−.68 < dot(direction,normal) < −.30` unknown; all other directions known.
For one fully compatible anchor, the exact combined E is pi regardless of mask.

| Accepted phase | Reconstructed coverage before clamp | Current gathered E | Error from pi |
| --- | ---: | ---: | ---: |
| 0 | 1.01486124 | 3.18828061 | +1.4861% |
| 1 | 1.01380868 | 3.18497391 | +1.3809% |
| 17 | 1.01346891 | 3.18390647 | +1.3469% |
| 41 | 1.01307924 | 3.18268229 | +1.3079% |

This is a numerical shader-model reproduction, not a new GPU fixture or a claim
that it explains the whole Cornell difference. Existing constant-field tests
exercise full/constant half coverage; they do not exercise this angular mask
after the GPU filter and independent clamp. Nonlinear clamps and recurrent
filtering also warrant a separate energy/reference check; the earlier ROI mean
changes alone do not prove a global energy loss or identify this finding as
their cause.

Correction boundary: make coverage bounds and known-energy reconstruction
consistent while preserving unknown fallback and nonnegative transport. Verify
arbitrary angular masks, radiance contrast and phase changes against direct
cosine quadrature, including the angular filter; do not only add samples or
loosen the constant-field tolerance. Keep physical SH angular approximation
limits distinct from missing off-screen geometry.

### F3 — P2, corrected: screen-only mode maintains unused acceleration structures

Location:
[deferred_renderer.cpp:195](../../../../engine/runtime/render/deferred_renderer.cpp#L195).

RayTracingScene::Prepare is gated on the global RT capability flag, before
actual pass-consumer demand. Its build-required flags enter graph conditions
even when neither PT nor ray-query shadows is active. A screen-only Vulkan GI
run therefore retains AS storage and refits the TLAS on object motion. This
is inherited infrastructure behavior; the world producer is not implemented
and cannot be its consumer in this review.

The same Debug motion run reported PT=false, ray_query_shadows=false, 4,864
bytes of AS storage, and four recorded TLAS updates for five instances at
frames 393, 429, 484 and 532. Each diagnostic had recorded_build_count=1,
mode=update and stage=retired. These are actual updates, not merely allocated
handles or inferred GPU work. No optimized moving-scene cost is claimed from
Debug timings. The earlier large Sponza AS residency is separate evidence,
not this fixture's allocation size.

Correction boundary: derive explicit, capability-resolved AS/table consumer
demand for PT, query shadows and future world GI. Preserve lazy first use,
graph dependencies and submission-safe retirement; do not turn off AS needed
by active area shadows or duplicate the RT scene for GI5.

Exit evidence: screen-only PT/query/world-off holds zero AS build/update work;
each actual consumer prepares valid data before use; toggles, dirty transforms,
rejected frames and renderer-generation retirement remain safe.

## Quality and budget gates, distinct from bugs

- Current GI4 is screen-dependent, one-hit transport with an explicit local
  fallback. Unknown geometry, multi-bounce light and sharp angular visibility
  are not recovered by increasing the fixed ray count. The fresh same-viewport
  PT reference is preferable to the historical image, but beauty includes
  transport/material/specular differences and is not a diffuse error AOV.
- Temporal feedback reduced measured fluctuation and shifted local ROI means.
  Compare raw, spatial, temporal and recurrent outputs using frozen inputs and
  linear irradiance before accepting brightness or response accuracy. A darker
  or blurrier patch alone is not proof of improved quality.
- Current 256/16 conservative added screen payload is 184.939 MiB at 1080p.
  GI5's combined budget is **256 MiB**, so adding its planned 60 MiB atlases
  leaves about 11.06 MiB for metadata/scratch and other additions. It is tight,
  not an automatic proof of exceeding GI5's budget. Physical AS/retained
  generations are reported separately; GI3's 128 MiB gate is already missed.
- Cornell's optimized GI4 graph median is 6.66 ms, including about 3.44 ms for
  64-sample finite-area source lighting. This is not the incremental GI cost.
  PT1 measured 3.07 ms and PT4 7.88 ms at different per-frame quality. The final
  256/16 Sponza tier still lacks three paired optimized acceptance windows.
  None of these observations establishes a generally faster GI tier.
- `DirectionSize=16` is compile-time; the exposed `rays` parameter controls the
  fallback, not the 256-direction probe atlas. Define an explicit lower-cost
  quality tier before using ray-count UI changes as a complete budget control.

## Ownership and lifetime review

The new probe layout/targets/pipelines stay in ScreenProbeGatherPass; filtered
history and its guides use TemporalIrradiancePass and the same accepted bank.
Graph Load preserves gathered MRT data without sampling its predecessor in the
same pass. Required-pass/submission rejection gates history publication.
Graphics still owns native resources and safe destruction; Render does not
load arbitrary assets or own a second scene. No new ownership/lifetime defect
was confirmed in the inspected paths. This does not close every rollback,
failure-injection or normal-shutdown gate.

## Round 1 validation

- Source/contract review at the baseline above, including submitted history,
  graph/provider/prepared assets, lighting packing, MRT handling and revision
  owners. Existing GI4 build/cross-API evidence reused for unchanged source.
- Previewed and ran
  `ctest --test-dir build -C Debug -R '^(RenderWorldTest|TemporalIrradianceTest|ScreenProbeGatherTest)\.' --output-on-failure`:
  26 tests passed. Their passing status does not cover the new masked SH case
  or demonstrate continuous moving-scene temporal stability.
- Ran build-only `gi4_review_math.py`; numerical findings above saved in
  `build/gi4-review-math-results.json`. Runtime commands/stats used MCP; motion
  and AS observations saved in `build/gi4-review-motion-results.json` and the
  session stores. No raw IPC, PT run or performance sampling was needed.
- Debug Vulkan fixture used normal validation and the Default desktop; source
  inputs match the previously built artifact. No build was required for this
  review. No engine/test source changed.
- Documentation check: 23 Markdown files / 738 local links, no new failures;
  five historical anchor findings were verified unchanged. Scoped whitespace
  check passed. Restored RelWithDebInfo Vulkan Cornell GI4 with PT off, finite
  area queries and TAA on; runtime reported valid histories and no required
  graph failure. Review documents remain uncommitted.

The original correction order was F1, F2, F3, then GI5.1. The following round
records those corrections without replacing the baseline observations above.

## Round 2 corrections and evidence

- **F1:** RenderWorld now distinguishes structural edits from actual rigid pose
  changes with unchanged mesh/material/scale/flags. Existing full revisions
  still drive RT/visibility caches. GI retains accepted guides/banks on rigid
  changes, with reuse capped at 0.5 for four accepted updates. Structural,
  material, light and environment changes still reset; rejected submissions
  invalidate pending history. This is conservative global reactivity, not
  spatial dirty tracking. Four half-weight updates retain at most 6.25% of an
  old estimate when current inputs are fixed; recurrent spatial feedback and
  real moving-scene response still require separate quality measurements.
- **F2:** Gather applies the coverage clamp's scale to known RGB too, including
  zero/negative SH coverage. The unknown fallback remains explicit. A stdlib
  numerical regression reads the production GLSL bound and checks masked
  constant fields across five phases, contrast and edge cases. This closes the
  specific mask-energy mismatch, not SH approximation or physical PT error.
  Freshly building the real test owner also exposed a 2.1–2.3e-6 normalization
  error against the existing 2e-6 tolerance; double CPU accumulation fixes it
  without changing float uniforms or relaxing the test.
- **F3:** The existing renderer resolves PT/query consumer demand, including
  pipeline feature overrides, before RayTracingScene preparation. Inactive
  frames expose no scene/table/build work; completed caches retain their owner
  and can resume lazily. Disabling queries after use does not promise immediate
  AS memory release. A fresh forced-query-off GI4 root with RT capability still
  enabled reports zero AS bytes and zero builds, before and after motion.

Rebuilt Debug `KimPeanutEngine`, `RenderSystemTest`, `RenderPassScheduleTest`
and optimized `KimPeanutEngine`. Previewed and passed **62 focused tests**;
the numerical regression is registered as `ScreenProbeReconstructionMath`.
Earlier 26/82-test evidence did not rebuild the owning RenderSystemTest after
the 256-direction change; it is superseded by this fresh run. Both shader API
variants compile. Normal Debug Vulkan motion/toggle checks retain reset count
3 across rigid moves and add no AS updates while consumers are off; enabling
queries resumes a valid TLAS update. Vulkan textured Sponza and Vulkan/OpenGL
Cornell render with valid history and no required graph failure, PT disabled.
The [journal](../../../../.spec/journal/2026-12-05-render-gi4.md) records commands,
captures, the initial test failure, runtime conditions and limits.

Keep GI4 opt-in. Full-rate moving-scene ghosting/reference response, additional
optimized pairs, physical transport error, and broader lifetime/failure gates
remain open. No new performance improvement or GI5 implementation is claimed.
