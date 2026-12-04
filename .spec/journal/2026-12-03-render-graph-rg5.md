# RG5 execution journal — 2026-12-03

- Baseline: 20978f1 plus unrelated Live2D working-tree changes, preserved.
- Contract: [spec](../specs/render-graph-rg5.md).
- Status: investigation and implementation in progress; no acceptance yet.

## Investigation and reference

SceneDrawListBuilder already resolves opaque section packets; SceneDrawRecorder
retains submitted transform history and scalar recording. FrameContext owns
safe-slot mapped uniforms and persistent descriptor caches. Material pipelines
are resolved from prepared immutable shader programs. OpenGL currently ignores
first_instance. The graph owns pass ordering; only admitted opaque intra-pass
work may be grouped. Shadow/UI/external ordered recording is kept intact.

Inspected bgfx `examples/05-instancing/instancing.cpp` through GitHub MCP at
commit `692400475b7f1edb7987c154ee15bb465d84300a` (blob
`4a845c7a150344f962a83ac0cbe8f51bd2d785cd`). Its example explicitly selects
scalar/instanced programs, checks available instance capacity and uses a bounded
frame allocation. Adopt explicit ABI, capacity and comparative measurement;
do not copy its vertex ABI or skip instances when capacity is exhausted.
KimPeanut's first consumer uses bounded uniform arrays through its existing
frame owner, preserving motion and selection rather than adding a speculative
general storage-buffer or multi-stream abstraction.

## Implementation and initial build

The first build compiled RenderSystemTest but its post-build test discovery
failed with Windows loader code `0xc0000135`: the Assimp runtime DLL was absent
from the test directory/search path. This is an environment/deployment failure,
not a C++ compile failure. Subsequent scoped builds add `third_party/assimp/bin`
to the process-local PATH. No vendored code or global environment was changed.

The native `instanced` shader variant shares the production G-buffer sources.
Bounded uniform blocks retain current/previous transforms, temporal identity and
selection. One stable allocation holds both arrays, so allocation failure leaves
space untouched for scalar fallback. Batch slots are compact within a frame;
native binding rejection remains a failed recording, never a successful fallback.
Graph parameters select instancing and ordering; dynamic metrics report actual
batch/scalar counts, changed uniform bytes and explicit split reasons.

## Acceptance thresholds fixed before comparison

Use a stationary camera with TAA disabled for deterministic scalar/instanced
image comparisons: identical extent; base-color and selection max channel error
<= 1/255, scene-color mean absolute error <= 1/255 and <= 0.5% pixels differing
by more than 8/255. TAA-on captures separately verify history recovery. Motion
history, rejected submission and ordered-alpha exclusions also have unit oracles.
For rebuilt RelWithDebInfo, require repeated-mesh G-buffer CPU p50 improvement
>= 10%, unchanged logical work, GPU p95 regression <= max(0.25 ms, 10%), and
small/heterogeneous G-buffer CPU p50 overhead <= max(0.1 ms, 10%). Record total
frame and memory too; do not infer total-frame benefit from draw reduction.
Runtime transaction generations retain separate rollback targets, so process
memory is reported with that fixed isolation overhead identified.

## Debug contracts and first Vulkan run

Final Debug build succeeded. Previewed and ran 83 affected batching, material,
frame, pipeline and renderer lifecycle tests; all passed. Previewed and ran 21
direct history/ABI/visibility/shadow/submission consumers; all passed. The
GraphicsContractTest executable passed 31 tests. Assimp PATH workaround was
local to each invocation.

Debug Vulkan on a visible GLFW30 Default-desktop window rendered 512 objects in
9 G-buffer draws, versus 512 with the runtime instancing override disabled;
logical triangles stayed 1024. With TAA disabled, paired base_color and
scene_color PNGs were byte-identical at 1201x655. No allocation fallback or
required-graph failure was reported. Debug timings are diagnostic only.

The Computer Use plugin refused the target with `Computer Use was not approved
to use kimpeanutengine`; no input was injected or alternative UI input used.
Interactive picking is therefore unverified; per-instance selection packing
and identity/history reordering have unit coverage. MCP stop owns the test
process but is not evidence of a normal window-close teardown.

Level reload reassigns Actor handles. One transform request after reload hit the
camera; immediately reloaded and looked up Tile 000 by name before the actual
object-motion check. The corrected transform retained its scale and produced a
new scene capture. An earlier `moved-tile` PNG is not motion evidence. Native
float arguments need a non-integral JSON representation through this transport.
Later captures after repeated reload/settings changes timed out or were
capture_rejected; these are not passing screenshots. Restart before further
backend checks. Four fixture tiles now use negative local Y scale to exercise
winding splits on the next fresh load; the initial exact parity capture used
the original all-positive fixture.

OpenGL freshly loaded the mirrored fixture: 14 native G-buffer draws (10 batches,
508 instanced objects, 4 scalar draws), 1024 triangles, six winding boundaries.
Paired TAA-off base_color and scene_color captures were exactly identical to
512 scalar draws at 1201x655. Both backend windows were verified visible on
Default; neither was foreground. The authored negative local Y affects normals
while retaining this plane's vertex positions, so the darker tiles are expected
and match the scalar baseline. Canonical textured Sponza also rendered on Debug
Vulkan with all 81 tracked texture dependencies resident, 288 scalar sections,
no batches or required graph failure; base_color and scene_color were inspected.

Final review found the existing visible-section builder sorted by state before
the G-buffer's selected sort. Its existing overload now permits the caller to
defer that sort; G-buffer applies exactly one chosen policy. Other callers keep
the previous default. Optional instance-pipeline lookup joins the existing
per-material resolution cache. This changed revision is rebuilt and retested
before optimized sampling. RelWithDebInfo initially built successfully with
the existing MSVCRTD LNK4098 warning; no timing was accepted from that earlier
revision.

## Performance correction before acceptance

Stopped the initial optimized comparison after three diagnostic windows: native
draws fell from 512 to 14, but observed G-buffer CPU medians were 2.664 ms scalar
and 2.904/3.196 ms instanced. These are diagnostic observations, not accepted
paired performance evidence. The interrupted sampler did not persist its raw
samples; final runs must write each completed window before yielding.

Source inspection found both matrices regenerated for every static instance on
every recording. The scalar path has substantial existing frame/binding reuse;
draw reduction alone was insufficient. Extend SceneDrawRecorder's local packing
operation with exact current/submitted-transform reuse, keyed by generational
handle. Keep selection fresh, invalidate on history/reset or movement, prune
removed handles when snapshot revision changes, and clear on teardown. No GPU
resource or dependency ownership changes. Placement check:
`build/rg5-placement-cache.log` passed. A new consumer test covers warm reuse,
selection changes, history reset and generational replacement; the existing
reordered-motion/rejected-frame test remains the acceptance oracle.

Further owner inspection found the more direct issue: UpdateStableUniform used
memcmp against mapped GPU upload memory. Vulkan requests HOST_VISIBLE and
HOST_COHERENT but not HOST_CACHED, so CPU reads are not a cheap unchanged test.
The batch compares 11264 bytes per slot, including its bounded padding. Replace
that read with exact comparison of bytes retained in the existing stable-uniform
record. Both scalar and instanced controls use this revision. A local transform
cache prototype was removed before acceptance to avoid extra invalidation and
retention state when the existing storage owner can solve the issue. The warm
selection/reset/generation test remains without cache-specific assertions.
An added FrameContext contract covers owned source bytes, unchanged frames,
changed uploads and key-range replacement. Placement:
`build/rg5-placement-uniform-cache.log` passed. CPU retained bytes are bounded by
the existing stable allocations and cleared by Cleanup; no new GPU owner exists.

The first storage-change test build caught an omitted FakeBackend probe in the
new test constructor (C2512); fixed the test setup and rebuilt. Final Debug
engine and scoped test targets build; previewed 38 FrameContext, draw-list,
instance-recording and renderer lifecycle tests all pass, including both added
warm identity and stable-uniform ownership/range tests. Final Vulkan fixture
captures after the CPU-copy change match the saved scalar base/scene images
exactly. Debug validation remains enabled by the standard non-NDEBUG build.

## UI CPU observation during validation

User reported OpenGL UI Total cost, not delayed display. Existing semantic UI
snapshots expose build/submit values without new instrumentation. A Debug
OpenGL Sponza sample showed 20.67/6.46 ms (27.14 ms total). Optimized repeated
fixture observations showed Vulkan 0.90/0.35 ms and OpenGL 0.94/1.07 ms, with
later OpenGL variability; these are diagnostic point samples, not matched
acceptance windows. Do not compare Debug with optimized timings as a speedup.
Actual CMake flags are Debug `/MDd /Zi /Ob0 /Od /RTC1`, RelWithDebInfo
`/MD /Zi /O2 /Ob1 /DNDEBUG`. Much of the Debug observation is common UI building,
not solely OpenGL GPU work. No UI source was changed during this investigation.
Profiler clipboard JSON is already generated only on button activation; it is
not a per-frame serialization bug. Matched RG5 OpenGL samples also retain
editor-composite CPU/GPU values to distinguish submission from UI CPU cost.

## Fragmented-capacity correction

Final review reproduced a real failure with 100 objects in 50 two-object winding
groups and a 64 KiB arena: several fixed-size batches consumed the arena and a
later scalar fallback failed. Forty objects fit at the fake backend's 16-byte
alignment and were insufficient to reproduce it. The 100-object regression
failed before the correction (`rg5-capacity-repro100.log`).

SceneDrawRecorder now computes conservative scalar suffix reserves, including
material values/index bytes and one shadow object record per snapshot handle.
FrameContext checks that reserve before a new stable allocation; reuse of an
existing allocation costs no new space and remains allowed. This keeps arena
ownership in FrameContext and packing policy beside the recorder. The regression
checks complete geometry and remaining shadow space across repeated frames.
Previous optimized samples are retained as pre-reservation diagnostics; final
checks and timing are repeated on the corrected revision.

The corrected 100-object regression passes. Alternate frame-buffer writes can
overlap stable uniforms, so FrameContext invalidates retained bytes on successful
overlapping writes and checks its own uniform bounds. The ownership/range test
also covers this invalidation. No new GPU object or shared mutable owner was
introduced. Final reservation placement check passed:
`build/rg5-placement-reservation.log`.

User requests final Vulkan textured Sponza with ray tracing in both Debug and
RelWithDebInfo. Validate hybrid ray-query shadows and explicit path tracing,
record actual mode from stats, and retain final captures. Debug uses the normal
validation-enabled configuration; optimized timings remain separate.

Final corrected Debug build passes. Previewed and ran 42 affected FrameContext,
draw-list, instance recording, lifecycle, submitted-history and generic submission
tests; all passed, including the previously failing capacity case over three
frames and alternate-write invalidation. Earlier unchanged asset/pipeline,
visibility/ABI and Graphics checks are reused at their validated revisions.

## Vulkan Sponza RT checks before the last admission refinement

Final Debug EXE SHA-256:
`7DCF98F71E5ABCF93304BE14B20CBA547744CCC4073FD719613DBAA8BCB4AB8F`.
Final RelWithDebInfo EXE SHA-256:
`C8B14E8A14CD11E87AD683B0CA8E4FD49A090525F751B4DE9035B77327427FCC`.
Both launched textured `level/sponza.level` with `pipeline/scene3d.renderpipeline`,
Vulkan, and ray tracing available, on visible Default-desktop GLFW30 windows.
Both verified `hybrid_ray_query` with ray_query_shadows_active=true, then
`path_tracing` with path_trace_active=true, one sample per dispatch, 8 bounces,
ray-pipeline visibility and all tracked textures resident. Debug reached 582
samples; the optimized recorded probe reached 273. Base, scene and full-window
PNGs are retained under `save/screenshots/validation/rg5-final-{debug,release}-vulkan-sponza-*`.
No required graph failure or Vulkan validation error was observed. Debug remains
validation-enabled; optimized timings are separate. Full stats are retained in
`build/rg5-final-{debug,release}-vulkan-rt.json`.

The final Sponza cost-control activation hit RG4's default 1 GiB isolated-candidate
budget (estimate 1588138551 bytes). Active rendering remained accepted and the
rejected candidate was not sampled. The controlled retry uses a bounded 2 GiB
candidate budget with the normal OS-budget guard still active. This is a live
request setting, not a source or device-budget change.

Balanced Sponza controls reproduced ~0.2 ms admission overhead with no compatible
groups (288 scalar sections in both modes). State-key rejection now precedes
transform eligibility checks for singleton boundaries. This skips work once
pipeline/material/geometry already forbids grouping; it preserves packet order
and records the first state boundary. A heterogeneous-state contract covers the
scalar outcome. Previous timing files remain diagnostic; final measurements use
the fast-admission revision.

Fast-admission Debug build and previewed 43 affected tests pass. The change is
limited to CPU batch planning and its new contract; shader/data ABI and GPU
commands are unchanged. Both configurations are rebuilt for final sampling.

## Accepted revision and measured result

Accepted Debug SHA-256:
`0F8AE21236DDDF82063F379A03246E158E7B95085442C0E41722D52E11FC44DC`.
Accepted RelWithDebInfo SHA-256:
`657526F50A77D00DDC49BC71146A7024B712C4C8E3F7D5F4AD91F0E318A5CBF4`.
HEAD remains `20978f1`; RG5 and the preserved Live2D work are uncommitted.

Final matched Vulkan raster runs use the optimized EXE, 1201x655, startup fixture
cameras, draw_policy=0, TAA on, actual PT/ray-query shadows off, resident textures,
at least 180 completed warm-up frames per generation and eight distinct completed
frame samples per mode. No build or tests ran during sampling. Quantiles below
use NumPy's linear interpolation over the saved samples, rather than the sampler's
lower-order progress estimate. Preparation, snapshot/culling, uniform writes,
record, GPU and frame fields remain in `build/rg5-perf-accepted-*.json`; sort and
packing are included in the G-buffer CPU scope, not independently timed.

| Fixture | Scalar / auto draws | CPU p50 scalar / auto (ms) | GPU p95 scalar / auto (ms) | Frame p50 scalar / auto (ms) |
| --- | --- | --- | --- | --- |
| Repeated 512, four mirrored | 512 / 14 | 1.3066 / 0.5402 | 0.1964 / 0.1961 | 9.9790 / 9.0189 |
| Textured Sponza | 288 / 288 | 0.6278 / 0.6030 | 2.4237 / 2.3981 | 9.9871 / 9.9915 |
| Small R7 fixture | 7 / 5 | 0.1143 / 0.1012 | 0.4994 / 0.4137 | 9.7474 / 10.0177 |

Logical triangles remain 1024 / 9539743 / 2898 respectively. The repeated fixture
has 10 batches, 508 instanced objects, four scalar draws and no allocation fallback.
Its G-buffer CPU median falls 58.7%; native draws fall 97.3%. Frozen CPU/GPU/small-
workload thresholds pass. Frame pacing is active (a small-scene probe reported
7.045 ms frame pacing and 9.902 ms game pacing), so this is not an uncapped FPS
claim. Eight samples per mode establish scoped engineering evidence, not a broad
benchmark across hardware/scenes.

Process-local VRAM p50 is unchanged between the two modes in each matched pair:
585.93 MiB repeated, 1474.18 MiB Sponza, 671.43 MiB small. RG4 keeps a rollback
generation; these totals include that isolation overhead and are not an isolated
instance-buffer allocation measurement. Retained CPU uniform bytes are bounded
by the existing stable arena lifetime; their separate process RSS cost was not
measured. A/B controls include the CPU-byte comparison correction in both modes;
they do not compare startup/variant preparation against an earlier executable.

The accepted Vulkan and OpenGL repeated-fixture base_color and scene_color PNGs
are exactly equal to their saved scalar baselines (max/mean error zero), TAA off,
same extent/camera, including the mirrored tiles. Accepted captures use
`rg5-accepted-{vulkan,opengl}-instanced-{base,scene}.png`. Final OpenGL reports
14 draws, 10 batches, 1024 triangles, no fallback and no required graph failure.

## Completion evidence and remaining scope

- Reused SceneDrawListBuilder, SceneDrawRecorder, MaterialSystem/Resolver pipeline
  caches and FrameContext allocation/binding/safe-slot ownership. State admission
  stays local to draw planning; array packing and reservations stay with the
  recorder. Frame orchestration only chooses policy, records batches/fallback
  and publishes metrics. No new GPU owner, dependency direction or native type in
  common Render contracts. CPU stable payloads use the owning write APIs.
- Debug/optimized Engine builds pass. The final affected CTest preview selected
  43 cases; all pass. Across unchanged affected asset/pipeline/consumer and
  Graphics revisions, 139 distinct scoped test names have passing evidence in
  `build/rg5-test-evidence.json`. Full repository CTest was not requested or run.
  The real MCP engine runs on both APIs replace a separate GraphicsSmoke run.
- Exact final commands: `cmake --build build --config Debug --target
  RenderPassScheduleTest RenderSystemTest KimPeanutEngine -- /m:1`;
  `cmake --build build --config RelWithDebInfo --target KimPeanutEngine -- /m:1`;
  `ctest --test-dir build -C Debug -N -R
  '^(FrameContextTest|SceneDrawListTest|SceneInstanceRecordingTest|SceneDrawRecorderTest|RenderSystemLifecycleTest|SubmittedTransformHistoryTest|RenderSubmissionExecutorTest)'`,
  followed by the same selection with `--output-on-failure` instead of `-N`.
  Build/test PATH locally includes `third_party/assimp/bin`.
- Read-only UI investigation changed no Editor UI code. The ImGui scope checker
  passes for the three inspected files. No UI redesign/template release gate was
  invoked. Debug overhead observations are not performance acceptance.
- Interactive picking remains unverified because Computer Use denied engine
  access. Selection bytes, generational identity, motion across reordering,
  rejected submission and reset have unit oracles. MCP stop is not normal-close
  teardown evidence. No full submission/device-loss stress is claimed.
- Shadow instancing, transparent instancing, indirect draws, GPU culling and
  general storage buffers remain outside this bounded consumer. RG6--RG8 retain
  their own work. Debug and optimized final Sponza RT probes/captures are retained
  separately from pure-raster measurements.

Changed files, grouped by owner:

- Shader/fixture: `asset/shader/pbr_gbuffer.{shader,vert,frag}`,
  `asset/pipeline/features/gbuffer/gbuffer.renderpipeline`,
  `asset/level/rg5_instancing_fixture.level`.
- Asset/Resource: `engine/runtime/asset/shader.h`, `shader_program_loader.cpp`,
  `engine/runtime/core/resource/shader_processor.cpp`.
- Render: `render_world/scene_draw_list.{h,cpp}`, `scene_draw_list_builder.cpp`,
  `passes/scene_draw_recorder.{h,cpp}`, `deferred_lighting_pass.{h,cpp}`,
  `frame_context.{h,cpp}`, `material/material_system.h`,
  `render_resource_resolver.cpp`, `render_pass_declaration.cpp`,
  `deferred_renderer.cpp` under `engine/runtime/render/`.
- Graphics: `engine/runtime/graphics/backend/opengl/opengl_command_recorder.cpp`.
- Tests: `engine/test/support/fake_render_backend.h`,
  `engine/test/unit/render/{scene_draw_list_test,render_system_test}.cpp`,
  `engine/test/unit/asset/shader_program_variant_test.cpp`.
- Documentation: this journal, `.spec/specs/render-graph-rg5.md`,
  `docs/status.md`, and Render Graph `PLANS.md`, `TODO.md`, `overview.md`,
  `references.md`, `.plan/RG5.md`. Unrelated Live2D edits remain untouched.

Accepted EXEs were both rerun on Vulkan Sponza after the admission refinement.
Debug confirms path_tracing active (117 samples at its recorded probe) and
hybrid_ray_query active after switching. RelWithDebInfo confirms both modes;
the final path-tracing probe reaches 9882 samples, 8 bounces, resident textures,
no required graph failure. Both are visible on Default and their GLFW30 windows
were actually foreground at the final probes. Accepted captures use
`rg5-accepted-{debug,release}-vulkan-sponza-*`; full returned stats are in
`build/rg5-accepted-runtime-evidence.json`. No VUID/error was found in these run
logs. The optimized path-traced Sponza process is left open for user review.

Final placement (`build/rg5-placement-final.log`) and diff whitespace checks pass.
Semantic review confirms no new GPU owner, native type leakage or target cycle.
The final working tree contains source, fixture and documentation changes only;
build outputs, raw measurements, logs and captures remain ignored. No RG5 commit
was requested or created.
