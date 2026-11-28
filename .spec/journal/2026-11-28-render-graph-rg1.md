# RG1 — Main Graph Components Implementation

- Status: current-consumer source implementation complete; scoped checks passed;
  broader acceptance remains open. [Review](../../docs/render/render_graph/.review/RG1.md).
- Date: 2026-11-28.
- Spec: [completion program](../specs/render-graph-completion.md).
- Plan: [RG1](../../docs/render/render_graph/.plan/RG1.md).
- Baseline: `6c66fda` plus this chat's documentation and unrelated Editor/Audio edits.

## Boundary and placement

Operation: make compiled dependencies, physical storage, requirements, recording
outcomes and resource lifetime agree. Reuse the graph compiler/frame cursor,
bindings/executor, current pass owners and Graphics allocation/state owners.
Do not introduce a second scheduler or move Render policy into Graphics.
Compilation performs the structural analysis once; frame execution uses cached
indices and necessary cheap identity/readiness checks.

Candidates inspected: graph/compiler/frame/bindings/executor; SceneDrawRecorder,
DeferredLightingPass/ShadowPass; RHI recorder/target contracts; existing graph,
RenderSystem and fake-recorder tests. Pre-edit placement search for
IsBlockedByFailedProducer/ApplyPassTransitions/RequireBufferUsage/RecordShadowCaster
passed structural checks. GPU ownership remains Graphics-owned; native types do
not enter Render contracts. Source edits preserve existing Editor/Audio changes.

## Validation scope

Build RenderGraphTest, affected RenderSystemTest/GraphicsContractTest and engine
serially as needed. Preview scoped CTest selections before running. Runtime
acceptance uses Debug Vulkan validation and OpenGL, canonical textured Sponza,
failure/recovery and capture/poll on the Default desktop outside the sandbox.
No runtime or performance result is claimed before it is actually collected.

## Implemented boundary

- Compiler retains content, preserving, explicit-success and storage-order
  dependency records. Physical overwrite ordering is added after content culling;
  old readers are protected without reviving discarded writers. Unproduced
  exports fail; requirements are retained across scope/stage changes.
- Resource descriptions reuse RendererFrameTargets and TemporalAaPass. Bindings
  reject incompatible descriptions, aliases, split version storage, unsupported
  ranges/attachment operations and attachment feedback. Exact graph/physical
  certificates support optimistic checks across unchanged frame bindings.
- Common recording retains descriptor descriptions and carries texture/buffer/AS
  stage intent. The local checked pass recorder rejects undeclared bindings and
  attachment/transition ownership bypasses. Storage images/buffers carry explicit
  read/write access. Shadow recording consumes this recorder directly.
- Command failures and callback exceptions fail their pass. Reuse has a distinct
  outcome and skips write transitions/clears. Shadow and AS caches join existing
  scene/TAA/PT submitted-acceptance handling. Executor destruction returns leases;
  physical quarantine/destruction remains in Graphics.
- RenderSystem withholds failed graph scene/debug views from application fallback
  presentation. This uses a neutral Render failure query, without Editor coupling.

Graphics common APIs gain additive stage overloads and descriptor-description
queries. No native type enters Render, no new thread or scheduler is introduced,
and imported ownership does not change. GraphPassRecorder stays local because its
knowledge/lifetime are one checked pass callback. VulkanResourceStage is a focused
backend mapping reused by the target, buffer and AS state owners.

## Investigation and corrections

The first rebuilt compiler/frame/compatibility selection passed 46/46. The next
71-case selection found three failures: a stale ray-query-stage expectation, an
external-transition test now rejected earlier for missing bindings, and a fake
backend assigning one handle to every attachment. Tests/fake metadata were
corrected. The expanded direct-consumer selection then passed 136/136.

The first visible Vulkan launch (PID 14620, Default desktop, GLFW30 visible;
foreground request returned false) reached fully resident Sponza. The new checker
rejected PT history because storage descriptors lacked read/write intent. This
was a real missing common contract, corrected with StorageBindingAccess and a
read-only-history/write-rejection regression. That failed-graph run also exposed
the application's existing fallback presentation sampling failed graph views;
Vulkan reported layout VUIDs. The failed-view guard and its recovery test address
that path. These initial results are diagnostic failures, not acceptance.

Switching that initial process to raster/query recorded GBuffer, SSAO estimate /
filter, TAA, tone map and external composite; directional/point shadows reported
reused. Texture residency incomplete count was zero, viewport 1187x661. Runtime
capture/poll exported `rg1-vulkan-raster-scene.png` and
`rg1-vulkan-raster-albedo.png` under `save/screenshots/validation/`. The process was
closed normally before rebuilding. Corrected-runtime evidence follows below.

## Commands and evidence locations

Serial Debug builds used the actual RenderGraphTest target plus RenderSystemTest,
RenderPassScheduleTest, GraphicsContractTest and KimPeanutEngine. GraphicsSmoke
is included in final backend acceptance. Initial successful expanded checks:

```powershell
$pattern = '(RenderGraph|RenderSystem|DeferredRenderer|SceneDrawRecorder|FrameContextTest|FullscreenPass|ShadowPass|TemporalAaPass|ScreenSpaceAo|HeightFog|PathTracingPass|RayTracingScene|BufferContract|RenderTargetValidation|RenderTargetReadbackContract|PipelineValidation|RayTracingContract|GraphicsCapabilities|RenderSubmission)'
ctest --test-dir build -C Debug -N -R $pattern
ctest --test-dir build -C Debug -R $pattern --output-on-failure
```

Preview selected 136: 122 Render and 14 Graphics checks; all passed in 29.23 s.
Later source changes require their rebuilt expanded selection before acceptance.
Ignored logs/results/scripts live under `save/diagnostics/rg1-20261128/` and
`save/rg1-*`; they are not source artifacts or performance evidence.

Post-edit placement with GraphPassRecorder/CommitSubmittedFrame/
ResourcePipelineStage/StorageBindingAccess passed structural checks. Semantic
review confirms owner reuse and native/common boundaries; this does not replace
runtime lifetime evidence.

## Gated and unverified work

General transient storage-buffer provisioning needs the RG6 consumer and common
storage/compute contracts. Current geometry/instance/scratch groups remain
Graphics-owned imports; no speculative buffer pool was added. Native submission /
device-loss recovery is not proven by rejected-command recovery. Historical
R5.2/R5.3 numerical parity/performance and broader scenario gates keep their own
acceptance authority. No RelWithDebInfo regression or speedup is claimed.

## Final validation — corrected builds

Validation level: scoped L4, because common RHI contracts and recording/lifetime
behavior changed. Serial builds of RenderGraphTest, RenderSystemTest,
RenderPassScheduleTest, GraphicsContractTest, KimPeanutEngine and GraphicsSmoke
passed. The strict stage check initially rejected TLAS build variants because
their AS-input read inherited the shader-read default stage; the authored build
input now explicitly selects automatic build-stage translation. The expanded
141-case selection then passed **141/141** in 32.04 s (127 Render, 14 Graphics).

Final seam review found CPU cursor adapters still callable on typed frames.
They now reject typed-frame use. A new regression and direct consumer closure
were rebuilt and selected with:

```powershell
cmake --build build --config Debug --target RenderGraphTest RenderSystemTest KimPeanutEngine -- /m:1
ctest --test-dir build -C Debug -N -R '(RenderGraphExecutorTest|RenderSystemLifecycleTest|DeferredRendererTest)'
ctest --test-dir build -C Debug -R '(RenderGraphExecutorTest|RenderSystemLifecycleTest|DeferredRendererTest)' --output-on-failure
```

Preview: 39 tests. Result: **39/39 passed**, 19.83 s. Across the 141-case run and
this final selection, 142 distinct targeted tests passed. Unchanged compiler /
Graphics contracts were not redundantly rerun after the adapter-only guard.

GraphicsSmoke was launched outside the sandbox on the verified Default desktop:
`build/engine/example/graphics/Debug/GraphicsSmoke.exe`. Vulkan/OpenGL, six frames
per API: PASS, exit 0, zero VUID lines. Expected invalid-geometry probes logged
their rejections. Evidence: `save/diagnostics/rg1-20261128/graphics-smoke.txt`.

### Visible Sponza checks

Corrected Vulkan process 17652 used Debug validation, Default desktop and visible
GLFW30. Foreground requests returned false; no foreground claim was made. The
fixture and authored camera were `level/sponza.level`; all recorded accepted
snapshots had zero incomplete tracked textures. PT at frame 2072 had 1,039 samples,
1187x661 viewport, successful PT/tone-map/composite and reused shadow outcomes.

`render.path_trace_fail_next` failed frame 2090: PT `failed`, PT tone map and
external terminal `skipped_dependency`. Snapshot at 2106 recovered with PT /
tone-map/composite executed and 1,072 samples. Retained failure sample count was
1,056. The counter did not advance for another failure during later checks.

Mode changed to `hybrid_ray_query`, then SSAO, TAA and fog settings were applied
through Runtime. All corresponding pass outcomes executed, TAA history became
valid, directional/point shadows reused cached output. `window.resize` to
1280x720 and `level.reload` succeeded; actual viewport reached 785x409. Later PT
reactivation, resize to 1600x900, minimize/restore and capture succeeded at
986x535 with samples increasing again. No performance timing is accepted from
these diagnostic Debug snapshots.

Cold AS history observed three BLAS builds (446 geometries / 892 geometry
buffers) and one TLAS build (three instances) retired at serial 1154. Reload
recorded a TLAS update retired at serial 3294. Warm frames had build passes
`not_in_plan`; this is distinct from failed or skipped builds.

OpenGL process 10272 used the same Sponza fixture and Debug configuration,
Default desktop / visible GLFW30; foreground request returned false. It reported
`deferred`, PT/query inactive, complete residency and executed raster/AO/TAA/fog /
composite. Resize/reload reached 785x409; capture and Viewer both executed in the
same captured-demand frame. All source fixtures and materials were left intact.

Both processes closed through their GLFW30 window. Corrected Vulkan flushed log:
**zero VUIDs**, only the two expected injected-graph error lines. OpenGL flushed
log: no error entries. Vulkan teardown reported AS=0, pipelines=0, binding sets=0,
address tables=0 and temporary build batches=0; two PT histories were released.

Runtime capture/poll outputs under `save/screenshots/validation/` include:

- `rg1-vulkan-pt-corrected-{scene,albedo}.png`
- `rg1-vulkan-pt-injected-recovered.png`
- `rg1-vulkan-raster-{lifecycle-scene,final-scene,final-albedo}.png`
- `rg1-vulkan-pt-resize-scene.png`
- `rg1-opengl-{lifecycle-scene,final-scene,final-albedo}.png`

Visual inspection confirmed textured Sponza in PT/raster and fog-enabled OpenGL.
The matching 785x409 albedo images have absolute RGB channel MAE 0.0334408/255,
p95 0/255 and 5.5534% pixels with any differing channel. Conditions include TAA
jitter; this is a cross-backend diagnostic comparison, not a frozen historical
R5.0 acceptance baseline. Scene-color parity is not inferred from albedo parity:
Vulkan used query shadows while OpenGL used raster shadows.

### Final-build diagnostic fixture and blocked Cornell

Final checked-seam build launch of `level/cornell_box.level` (PID 15428) failed
before Runtime startup: `objects[0].model`, logical model
`model/cornell-box/cornell-box`, is absent from the asset archive. This is a
fixture/environment limitation, not a compiler or Render source failure. No
source asset or archive was rewritten to bypass the missing model.

The available checked-in `level/r7_raster_fixture.level` ran on final-build
Vulkan process 28816. Default desktop, visible GLFW30 and exact foreground
identity were verified. PT frame 1602 had 56 samples, 1187x661 viewport and
complete texture residency. Injected frame 1623 retained PT failure and dependent
skips; frame 1646 recovered at 164 samples. Raster/query plus AO/TAA/fog then
executed with valid TAA history. Captures:
`rg1-vulkan-r7-final-{scene,albedo}.png`,
`rg1-vulkan-r7-injected-recovered.png`, and
`rg1-vulkan-r7-raster-final-{scene,albedo}.png`. Normal GLFW close: zero VUIDs and
zero remaining RT owner objects in the flushed teardown snapshot.

Final source placement and `git diff --check` passed. No full repository suite
was needed for this bounded dependency/consumer closure. RelWithDebInfo sampling
was skipped because a matched pre-change baseline and reviewed comparator are
not available; an unmatched timing sample would not establish regression.

## Changed files and completion boundary

- Graph: `engine/runtime/render/render_graph/render_graph.{h,cpp}`,
  `render_graph_frame.{h,cpp}`, `render_graph_bindings.{h,cpp}` and
  `render_graph_executor.{h,cpp}`.
- Composition/targets: `deferred_renderer.{h,cpp}`, `render_system.cpp`,
  `render_pass_declaration.cpp`, `render_target.{h,cpp}` and
  `renderer_frame_targets.{h,cpp}` in `engine/runtime/render/`.
- Pass owners: `capture_view_pass.cpp`, `deferred_lighting_pass.cpp`,
  `height_fog_pass.cpp`, `path_tracing_pass.cpp`, `scene_draw_recorder.cpp`,
  `screen_space_ao_pass.cpp`, `shadow_pass.{h,cpp}`, `temporal_aa_pass.{h,cpp}`,
  `tone_map_pass.cpp`; RT scene: `ray_tracing/ray_tracing_scene.{h,cpp}`.
- Common RHI: `command_recorder.h`, `ray_tracing.h`. OpenGL:
  `opengl_backend.cpp`, `opengl_command_recorder.{h,cpp}`, `opengl_descriptorset.h`.
- Vulkan: `vulkan_command_recorder.{h,cpp}`,
  `vulkan_acceleration_structure_owner.{h,cpp}`,
  `vulkan_descriptor_set_manager.{h,cpp}`, `vulkan_render_target_manager.{h,cpp}`,
  and new focused `vulkan_resource_usage.h` under the existing backend.
- Tests: `engine/test/support/fake_render_backend.h`, the five graph test files
  (compiler, compatibility, frame, bindings, executor) and `render_system_test.cpp`.
- Documentation: graph architecture/overview/roadmap/RG1 plan and review, RG0
  status linkage, parent roadmap/status, completion spec, this journal and scoped
  follow-ups in the canonical R5.2/R5.3 reviews.

No CMake/dependency direction, shader algorithm or GPU allocation owner changed.
The common APIs are additive; pass callback enforcement and shadow recorder
signatures deliberately tighten Render's contract. Implementation was handed off
uncommitted; the subsequent commit request separates the validation policy from
the Render Graph changes. Existing
Editor semantic-snapshot / Audio Player source edits remain unrelated.

RG1 source for current consumers is delivered. Full stage exit remains open for
Cornell availability, native allocation/submission fault evidence, the RG6 buffer
consumer and historical R5 image/performance gates. RG2 automatically extending
measurements, external declarations, reload and optimization stages remain planned.

## Non-Debug startup follow-up

At the user's request, rebuilt `KimPeanutEngine` with RelWithDebInfo, then
launched Vulkan / Sponza normally outside the sandbox. Build passed with an
LNK4098 mixed-CRT default-library warning. PID 24812's GLFW30 window was visible
on the Default desktop; foreground verification returned false. Runtime frame
4109 reported PT active, 840 samples, zero required graph failures and complete
texture residency at 1187x661. The engine was left running. This was startup
verification, not a performance sample or non-regression result.
