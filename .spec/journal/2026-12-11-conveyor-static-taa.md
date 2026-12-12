# Conveyor static TAA investigation — 2026-12-11

## Objective and boundary

User replaced the crossed model with parallel-slat conveyors, then prioritized
removing static aliasing before investigating motion shimmer. Acceptance: native
static geometry coverage converges promptly, is materially closer to a matched
2x spatial reference, and stays stable after settling. Preserve existing moving
surface/disocclusion rejection, submitted-only history and Debug validation.

Operation: accumulate unchanged scene coverage across jitter samples instead of
mistaking changes in sampled surface identity for a new scene. Inspected owners:
TemporalAaPass/history signature, SubmittedTransformHistory, RenderWorld revision,
TemporalJitterUv, temporal_aa.frag, GI5 tone-map wiring and temporal reprojection
tests. The resolve really executes and its output feeds tone mapping; the enable
flag/output wiring are not the problem. Strict per-pixel ID/depth rejection is a
candidate cause for thin coverage instability, not proof of every visible artifact.

Placement: keep GPU histories/lifetime in TemporalAaPass. A focused stationary
history value state belongs beside it and compares existing unjittered camera
matrices and O(1) RenderWorld revision, advancing only on submission. Reuse the
existing material/light/environment signature invalidation. The renderer only
supplies camera/revision; no new scene scan, worker or GPU resource. Keep the
moving path's guides/rejection and bounds. Do not add a global mutable state bag.
Placement evidence before edits passed for pass/renderer/shader paths.

Reference discovery: existing engine index; GitHub search found
`playdeadgames/temporal`. Read its `Assets/Shaders/TemporalReprojection.shader`
at `4795aa0007d464371abe60b7b28a1cf893a4e349` and Godot's
`servers/rendering/renderer_rd/shaders/effects/taa_resolve.glsl` at
`ce36686baa0de703ba87e24be3ab5d6cd6ee0a27`.
Both bound reprojected history by a current color neighborhood rather than
requiring one point identity forever. Godot also uses a nearest-depth footprint
for velocity and adaptive variance/disocclusion. Do not import these shaders:
our submitted identity and rigid-motion contracts differ. The narrow adaptation
here is an exact unchanged-scene path; broad footprint rejection changes and a
new spatial AA pass are deferred pending evidence.

## Planned validation

- Focused stationary state tests: first frame, stable frames, exact camera/view
  changes, geometry revision, invalidation and rejected submission.
- Build Debug affected Render consumers and native engine; preview and run only
  stationary/reprojection/transform-history contracts and direct consumers.
- Debug Vulkan conveyor correctness/captures; canonical textured Sponza base
  color and scene captures because this stage changes rendering behavior.
- RelWithDebInfo matched native-before/native-after/2x reference and settled
  frame variation. Runtime captures stay under save/screenshots/validation.
- No claim of universally alias-free rendering or motion quality from static
  captures. Report remaining limitations explicitly.

## Implementation and validation results

- `TemporalAaStationaryHistory` compares the exact unjittered submitted view and
  projection matrices and existing nonzero RenderWorld revision. Its pending
  value advances only after an accepted recorded TAA frame; invalidation drops
  pending/submitted state. This is a focused Render value state consumed by
  TemporalAaPass, not a new shared scene service.
- TemporalAaPass owns the state. Its existing signature still invalidates
  material/light/environment changes. The renderer supplies camera and revision
  and records the declared `stationary_samples` metric. No additional scene scan,
  GPU target, allocation, handle ownership or resource lifetime was introduced.
- The uniform grows from one to two vec4s. The unchanged-scene shader path uses
  the same output pixel's submitted color and averages linear coverage without
  cross-surface point-ID rejection or moving-neighborhood clipping. The existing
  moving branch is retained. Jitter expands from eight to 64 submitted samples.
  Stationary weight starts at 1/2, grows to 64/65, and respects the existing
  history scale; lower-than-default history feedback attenuates it. This changes
  the effective stationary weight relative to the old universal 0.9 feedback.
- Files: `engine/runtime/render/temporal_aa_stationary_history.h`,
  `temporal_jitter.h`, `passes/temporal_aa_pass.{h,cpp}`, `deferred_renderer.cpp`,
  `render_pass_declaration.cpp`, `asset/shader/temporal_aa.frag`, and
  `engine/test/unit/render/{temporal_reprojection_test.cpp,render_system_test.cpp}`.

Commands/results:

```
cmake --build build --config Debug --target KimPeanutEngine RenderPassScheduleTest -- /m:1
cmake --build build --config Debug --target RenderSystemTest -- /m:1
ctest --test-dir build -C Debug -N -R "TemporalAaStationaryHistoryTest|TemporalReprojectionTest|SubmittedTransformHistoryTest"
ctest --test-dir build -C Debug -R "TemporalAaStationaryHistoryTest|TemporalReprojectionTest|SubmittedTransformHistoryTest" --output-on-failure
ctest --test-dir build -C Debug -N -R "TemporalAaPassTest"
ctest --test-dir build -C Debug -R "TemporalAaPassTest" --output-on-failure
cmake --build build --config RelWithDebInfo --target KimPeanutEngine -- /m:1
```

All final builds pass. Preview selected 10 state/reprojection/transform tests and
three pass/consumer contracts; **13/13 pass**. A newly added test initially used
the wrong arity for `RendererFrameTargets::Cleanup`; corrected to the existing
zero-argument API before the successful build/test run. No source failure remains.

Debug Vulkan native conveyor frames execute stationary coverage (metric 64),
GI mode 3, PT off, TAA on, with no required graph failure. Normal Debug validation
is enabled; the retained conveyor and Sponza stdout/stderr contain no validation
VUID/Error/Fatal entries. Native Sponza startup took longer than the first 20 s
readiness wait while preparing CPU render artifacts (196 successful asset ops).
It subsequently completed with tracked texture residency complete, GI mode 3,
fallback reason 0, PT off, TAA on and no required graph failure. Captured and
inspected canonical textured Sponza base color plus scene color:
`conveyor-static-taa-sponza-{base-color,scene-color}.png` under the validation
capture directory. This confirms present textured output; a numeric matched
Sponza before/after quality comparison was not performed.

## Matched static quality

Final 24-conveyor fixture, accepted camera `[0,21.8,10] / [-40.3,-94.4,0]`, Vulkan
RelWithDebInfo, GI5 mode 3, PT off, tracked residency complete. Native 960×540,
spatial reference 1920×1080 with TAA off and identical aspect/FOV/camera. Capture
viewport crops are `(150,68,1110,608)` in native window captures and
`(177,68,2097,1148)` in the reference. Convert display RGB to linear display
values; downsample the 2x reference per channel with Lanczos. No alignment or
exposure fitting. ROI: x=200..799, y=115..514 within the native viewport.

| Measurement | TAA off | Settled stationary TAA |
|---|---:|---:|
| Reference MAE | 0.0442084 | 0.0226663 |
| Reference RMS | 0.0968783 | 0.0489330 |

MAE falls **48.73%**. Two settled captures have ROI RMS difference 0.00182973.
This is a limited RTGI-inclusive static comparison, not an alias-free guarantee
or a scene-linear radiance reference. The user approved the resulting static
view, then requested the motion baseline. Data: ignored
`build/conveyor24-static-quality.json`; images
`conveyor24-static-{off-960,on-settled-960,on-settled-b-960,2x-reference}-window.png`.

## Remaining limits and follow-up

- Moving jagging/moiré is reproduced and recorded, not repaired here. See the
  [motion baseline](2026-12-11-conveyor-baseline.md). Short inter-update camera
  holds can enter the stationary path (observed stationary count 1 during replay).
  A settle gate and moving thin-coverage acceptance remain an explicit next step.
- The stationary proof assumes visible geometry changes increment RenderWorld
  revision; no unsupported deforming/in-place GPU mesh mutation is certified.
- Static comparison uses GI5 at both resolutions; GI reconstruction itself can
  depend on resolution. It is not an isolated geometry-only TAA benchmark.
- Full repository CTest, redundant GraphicsSmoke, OpenGL, performance acceptance,
  a matched Sponza quality comparison and motion quality gates were not run.
  Native Debug Vulkan production scene checks supply Level 3 runtime evidence.
- A 3520×1937 reference window exceeded the existing conservative graph texture
  budget; the requested graph was rejected. Recovered by restarting and used the
  bounded 960/1920 comparison. `--resize` is viewer-only, so scene3d resizing uses
  the existing runtime `window.resize` command. These are captured workflow
  limitations, not passing evidence for those larger paths.
- Placement checks and scoped `git diff --check` pass. Unrelated user changes
  remain preserved. Documentation: this record, the conveyor baseline record,
  `docs/status.md` and the Render roadmap note.
