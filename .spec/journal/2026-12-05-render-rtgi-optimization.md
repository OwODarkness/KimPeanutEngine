# RTGI optimization execution — 2026-12-05

Baseline `5ef166e`; preceding profiling journal and roadmap edits are retained.
User requests both measured fixes; PT remains disabled. Unrelated Live2D files
remain outside the task. [Execution contract](../specs/render-rtgi-optimization.md).

Operation: preserve bounded screen-ray semantics while avoiding redundant ray
work, then reconstruct single-area-light visibility rather than issuing 64
per-pixel queries each frame. Candidates read: ScreenSpaceGiPass/shared shader,
DeferredLightingPass, ShadowPass, TemporalIrradiancePass/GiSubmittedHistory,
WorldIrradiancePass, frame-provider contracts, captures and shared RT scene.
Existing shader owns traversal; a focused AreaShadowPass owns cohesive raw /
history state and recordings, while DeferredLightingPass consumes visibility.
Map shadows/indirect irradiance have different state and consumers, so neither
existing owner should become an unrelated mutable state bag. FrameContext,
shared TLAS, prepared assets and graph transactions are reused. Placement on
candidate owners passes (`build/rtgi-opt-placement-before.log`).

Reference discovery/source evidence and the bounded design are in the spec.
No completion or performance result is prewritten. Required checks are pending.

## Initial implementation and corrections

Two traversal arithmetic candidates regressed Sponza fallback to 4.03–4.12 ms
and were discarded. Retained original arithmetic with bounded non-unrolled loops:
three initial optimized windows measure 3.847–3.849 ms versus 3.929–3.950 ms.
Final frozen-sequence behavior and stable matched timings remain pending.

Added independent AreaShadowPass visibility targets/history, explicit graph
contracts/providers, shared-TLAS trace/resolve passes, lighting consumption and
three captures. GI5 now uses a focused gi_source fragment: the former broader
lighting fragment's unused HDR and constant irradiance targets inflated the
conservative texture budget. Aliasing an independently written output was
rejected by the graph and discarded; the dedicated source removes unused passes
and resources instead. Earlier GI roots retain their existing source fragment.

Debug build 1 compiled the application but helper linking hit LNK1168 because
its verified workspace CPU helper process was running. Closed only that helper;
Debug build 2 passed. Initial startup budget and graph errors were corrected.
75 selected GI/history/activation tests and 102 graph/consumer/graphics tests
pass. The independent 4,096-variant legacy compatibility check is running.
Debug Vulkan Cornell records both area passes, valid history, PT=false,
ray-query shadows=true, and no required graph failure. PID 21604 was verified
on Default desktop with foreground GLFW30. This is correctness evidence only.

The initial 4-ray/3×3 reconstruction remained visibly noisy, confirmed by user
and diagnostics. It is not accepted. Revision raises the optimized trace to
16 stratified samples per half receiver, visits the 64-member grid in four
phases, uses a geometry/identity-aware 5×5 kernel, 16-frame history and exact
selected-receiver history lookup. All dirty epochs still reject stale visibility.
Quality and final optimized performance checks remain pending. A live native
candidate was rejected for an exhausted shared-memory block and restored the
active renderer; subsequent reference runs will use fresh runtimes to avoid
simultaneous history generations on this GPU.


Revision 16-sample Debug build and five owner tests pass. Fixed-camera TAA-off
settled shadow and direct-source pairs quantize identically at 8-bit, and the
visible penumbra is smoother. A later 64-sample reference capture is INVALID:
actor.query showed the user moved the camera to (-1.163,4.878,-2.472), so its
image error cannot be used as quality evidence. Asked for a short stationary
window and continued independent optimized compilation. The active reference
runtime remains PT-off. Temporary reference/frozen-GI defaults must be restored
before completion. No speed/quality acceptance is inferred from these captures.

## Delivered state and validation limits

The user requested closing the live test window. Disconnected MCP, sent normal
WM_CLOSE to PID-owned GLFW30 (22448), and verified engine_status process_running
false. No further engine launch is planned in this task. Restored authored
rotate_sequence=true, area_shadow_reference=false and reconstruction=true.
PT stays disabled. Code implements both requested changes; final quantitative
quality/performance acceptance remains open, especially motion and direct
64-sample image parity. The invalid moved-camera reference is not evidence.

Final selected validation (no full CTest):

- `cmake --build build --config Debug --target KimPeanutEngine RenderSystemTest
  RenderGraphTest GraphicsContractTest RenderPassScheduleTest KimPeanutPipeline
  -- /m:1`: stable build 2 passed; builds 3/4 rebuilt the app and owner tests
  after the noise correction, both passed. Logs are under build/rtgi-opt-*.
- `ctest --test-dir build -C Debug -N -R <GI/history/activation filter>`:
  previewed 75 tests. Final selected run passed 75/75 in 5.55 s.
- Separate graph/consumer/graphics selection previewed 102 tests excluding the
  long legacy-variant test, then passed 102/102 in 7.35 s.
- Previewed the single legacy-variant test, then ran
  `ctest --test-dir build -C Debug -R
  RenderGraphCompatibilityTest.AllConditionVariants --output-on-failure
  --timeout 1500`: passed, all 4,096 variants, 674.90 s. It overlapped Debug
  correctness/build work only; no performance samples were taken concurrently.
- `glslc` compiles Vulkan area trace/resolve, area-aware deferred lighting and
  masked world-GI shared traversal variants successfully.
- Debug Vulkan Cornell completed frames with ordinary validation, both new
  passes executed, history valid, 16 trace samples, one reconstructed area
  light, PT=false, ray-query shadows=true and no required graph failure. No
  Vulkan validation error was found in the inspected run log.
- Placement before/final checks passed. `git diff --check` passes.
- `cmake --build build --config RelWithDebInfo --target KimPeanutEngine
  -- /m:1` passed. The linker reported LNK4098 (MSVCRTD library conflict);
  this build warning is recorded, not attributed to the shader optimization.
  No optimized runtime was launched after the close request. Final
  performance sampling, frozen traversal comparison, canonical Sponza texture
  captures, OpenGL runtime fallback and matched shadow/motion images were not
  completed after the request to close live tests. Unit fallback/dirty/resize/
  rejected-submission coverage is passing; it does not replace those images.

Changed files / ownership:

- New `passes/area_shadow_pass.{h,cpp}` owns three targets (raw plus two
  three-attachment history banks), sampler, two pipelines, scene epochs and
  submitted-only swaps. `deferred_renderer.{h,cpp}` selects and delegates;
  `passes/deferred_lighting_pass.{h,cpp}` borrows reconstructed visibility for
  beauty and diffuse source. `render_target.h` grants this focused owner access.
- `render_pass_declaration.{h,cpp}`, render CMake and prepared asset catalog
  declare the two passes, readiness/capability bit, providers, layouts and assets.
  No backend dependency direction or GPU resource ownership changes occur.
  FrameContext and the common CommandRecorder/shared TLAS remain reused.
- `screen_space_gi.frag` retains arithmetic, budgets and rejection rules;
  `area_shadow.frag` plus three shader descriptors implement visibility and its
  consumer. Capture shader/service/commands/pass add raw/visibility/history views.
- GI5 root/raster/world-probe assets and world diagnostics forward these ports;
  new `features/lighting/gi_source.renderpipeline` omits unused compose outputs.
  `.gitignore` explicitly admits only these new authored assets.
- New `area_shadow_test.cpp`, render test CMake and the compatibility test cover
  activation/fallback/lifetime behavior and the appended readiness bit.
- This journal/spec, project status and the GI roadmap preserve acceptance boundaries. Prior
  bottleneck journal/roadmap edits remain. Unrelated Live2D files are untouched.

The added shadow payload is 48 bytes per half-resolution receiver: 9,894,864
bytes at 1201×685 and 24,883,200 bytes at 1920×1080. It is allocated only for the
supported live area consumer. The proposed 256 MiB combined GI budget is not
silently raised; it remains an acceptance issue. Unsupported/multiple-area and
low-roughness/metal receivers retain direct 64-query sampling. Current statistics
report reconstruction-path activation, not a GPU count of rejected upsample
pixels. No claim of PT-equivalent shadows or final overall speedup is made.

Four changed Markdown files pass a scoped local-link existence check (492 links).
Final Debug and RelWithDebInfo builds pass. Total selected tests: 178 distinct
cases, including the 4,096-variant case; the five owner tests also reran after
the noise correction. No changes are committed by this task.

Commit follow-up: the user requested a checkpoint commit, then opening canonical
Sponza. The checkpoint includes this implementation and its bottleneck evidence;
quality/performance acceptance remains open. Unrelated Live2D edits are excluded.
