# SL1 — Shader Lab for the render graph

**Implemented pilot.** The [command loop](#command-loop) describes the shipped
interface. The [execution spec](../../../.spec/specs/render-shader-lab.md)
tracks remaining acceptance work. The broader quality suite, portable saved
fixtures, arbitrary shader editing and promotion are still design targets.
This [Shader Sandbox](shader-sandbox.md) pilot uses existing graph contracts.
[RG8 acceptance](../render_graph/.plan/RG8.md) remains independent.

**Question.** Can a model isolate a rendering issue, test one shader and
measure a change on the same inputs? Start with [lighting and GI unit tests](#one-shader-per-unit-test).
For the first live capture, use the 5×5 SSAO filter. A 3×3 variant tests the quality tradeoff.
A second copy of the original shader is the control for noise and isolation.
Require [rendering quality](#rendering-quality) and [cost evidence](#metrics-and-decisions)
independently. A faster pass can still be a failed experiment.

```text
Live graph, one frame                 Private graph, repeatable
G-buffer.depth ──────┐
G-buffer.normal ─────┼─ freeze ────► immutable inputs ──┬─ slot A ─► baseline ───┐
SSAO estimate.ao ────┘                                  └─ slot B ─► candidate ──┤
SSAO filter.ao ──────── freeze ────► reference ──────────────────────────────────┤
Command ◄── report and evidence ◄── matched graph timings + pixel comparison ◄────┘
```

An **output tap** preserves what a producer wrote. A **replay** also needs
everything that producer read. A tap alone can feed a downstream slot.
For example, frozen filtered AO can be viewed or used as one lighting input.
It cannot reproduce the AO filter by itself. The reference is withheld from
the shader under test. Only the comparison pass can read it. In this diagram
the reference is the live output, which can itself contain defects.

## Isolation as a lab feature

Start from a symptom. Select the smallest experiment that still exhibits
it. The lab also supports ordinary A/B measurements without reducing a scene.
The model can change scope without changing the definition of failure.

| Scope | Keep running | Supply as data | What a pass proves |
| --- | --- | --- | --- |
| Shader unit test | One production shader program on a real device | Small typed textures, constants and records with analytic expected outputs | This shader satisfies these assertions on these inputs |
| Captured pass | The chosen production pass | Exact external reads, parameters and execution state from one frame | The pass reproduces the recorded result independently |
| Reduced scene | Required producers and interactions for a specific defect | Controlled geometry, materials, lights, camera and history | The same symptom responds to the same trigger under simpler conditions |
| Original scene | The affected production pipeline | Reproducible original workload and controls | The change addresses the reported issue in context |

### GI example from Sponza to Cornell Box

Suppose indirect light appears through a thin partition in textured
[Sponza](../../../asset/level/sponza.level). This is an example hypothesis.
The first result to preserve is the failure, before trying a fix.

1. **Record a failing pair.** Save the source revision, camera or motion
   sequence, actual GI and shadow modes, probe settings, geometry thickness,
   exposure, residency, history age and frame IDs. Mark a dark receiver and
   a lit control. Measure mean linear irradiance on the dark receiver divided
   by the lit control, plus local p95 and worst crops. Reject a near-zero
   denominator. Define limits from this fixture and a known-good
   control. Inspect `diffuse_source`, `diffuse_irradiance`, `gi_confidence`
   and `world_coverage` to find the first unexpected signal. Diagnostic PNGs
   locate regions. Use linear values for numerical acceptance.
2. **Reproduce the cause in a smaller scene.** Start with
   [Cornell Box](../../../asset/level/gi2_cornell.level) for bounce and color
   bleed. For leakage use the existing [sealed two-room fixture](../../../asset/level/gi5_thin_wall.level).
   Keep the relevant light, partition and receiver. Compare closed, open
   and reclosed states. Check the direct source stays dark when closed.
   Repeat the same intervention in Sponza where possible. Match the trigger
   and failure direction, with independent regions and limits for each scene.
   Comparing Sponza pixels directly to Cornell pixels has no meaning.
3. **Control the differences.** Keep PT off for [real-time GI](../realtime_gi/AGENTS.md).
   Verify effective screen/world tracing and ray-query shadows independently.
   The [Cornell GI5 probe grid](../../../asset/pipeline/features/realtime_gi/world_probes_cornell.renderpipeline)
   changes origin and spacing relative to [the general grid](../../../asset/pipeline/features/realtime_gi/world_probes.renderpipeline).
   Preserve wall thickness relative to probe spacing and its position in a
   cell when testing leaks. For screen-space defects preserve projected
   thickness and visibility. Replay the lead-in for temporal defects.
4. **Narrow the failure.** If irradiance is already wrong, investigate its
   producer or history. If irradiance is correct and the composed result is
   wrong, isolate composition. Freeze other inputs and vary one factor.
   If the smaller scene passes, record `not_reproduced`. Reduce Sponza in
   a private override by removing groups of objects or lights, keeping only
   removals that preserve the failure. Never rewrite the source level.
5. **Retest both.** Save the smallest failing case with its parent case ID,
   changed conditions, measured trigger and control. Require the original
   shader to fail and the candidate to pass the same check. Re-run Sponza
   with the original camera and modes before closing the issue. A small
   scene's performance numbers apply only to that scene.

### One shader per unit test

A unit test can start with synthetic inputs. No live capture, level load,
scene renderer, production graph compile or Editor is required. Run a single
draw with the actual prepared program, its fullscreen vertex stage, binding
layout and private target. Upload each required texture or buffer directly.
A one-pass test graph may provide checked recording. Assert exactly one draw
and identify the shader artifact that ran. No scene producer, post-process
or presentation draw may contribute. CPU and fake-recorder tests check the
fixture and bindings separately.

**Direct lighting.** For a suspect light, run the `bound` variant of
[deferred lighting](../../../asset/shader/deferred_lighting.shader) alone.
Use the layout from [RecordLighting](../../../engine/runtime/render/passes/deferred_lighting_pass.cpp)
and [ClusterLightingData::Pack](../../../engine/runtime/render/light/clustered_lighting.cpp)
with clustering off, ABI 2, and one enabled unshadowed directional record.
Supply flat albedo, normal, material, depth and zero emissive samples, camera
constants and valid neutral resources for every unused binding. Use black
IBL textures with IBL enabled. Turning IBL off selects a nonzero ambient
fallback in [the shader](../../../asset/shader/deferred_lighting.frag).

At the center of a 9×9 target set depth 0.5, identity inverse view-projection,
camera and normal along +Z, white dielectric albedo, roughness 1 and material
AO 1. A white unit light travelling along −Z gives N = V = L. The expected
linear RGB per channel is `0.96/π + 0.04/(4π) = 0.97/π`. Test disabled,
reversed, unit and 4× intensity independently. Expect zero, zero, 0.97/π
and 3.88/π. Check finite values and use a documented half-float tolerance.
For the two positive cases the nearest binary16 values are approximately
0.30884 and 1.23535. Clamping the second result to display white would fail.
With captured inputs, isolate a particular light by holding every surface
input fixed and comparing that record enabled vs disabled. Keep the complete
light list as a control for indexing or clustering failures.

**GI composition.** Run [gi_compose.frag](../../../asset/shader/gi_compose.frag)
alone with the [production bindings](../../../engine/runtime/render/passes/gi_compose_pass.cpp).
Disable constant-write and bypass modes. Supply beauty 2, diffuse fallback
0.5 with valid alpha, zero irradiance RGB and valid surface textures.
For confidence 0, 0.5 and 1 expect exactly 2, 1.75 and 1.5 per RGB channel,
with beauty alpha preserved. This catches double-counted fallback without
tracing any rays. It cannot diagnose an incorrect upstream probe sample.

**Execution.** Expose each deterministic case as an independently selectable
GPU GoogleTest and through the same case runner in the lab. The cases are
`lighting.directional.normal_incidence` and `gi.compose.confidence`.
[ShaderLabGpuTest](../../../engine/test/unit/render/shader_lab_gpu_test.cpp)
creates a real device without a level. The live command needs a scene renderer
for scheduling, then runs dedicated frames with retained presentation.
The [readback interface](../../../engine/runtime/graphics/backend/common/render_target_readback.h)
supports bounded native RGBA16F, R8 and sampled depth alongside ordinary
RGBA8 screenshot requests. Return case ID, input revision,
shader hash, expected and actual values, tolerance, first failing coordinate
and pass/fail status. Tiny correctness fixtures carry no speed verdict.

## Rendering quality

Give every slot a quality policy with an objective, reference provenance,
color space, masks, metrics, tolerances and required evidence. Ask three
different questions before recommending any change.

| Question | Comparison | Decision |
| --- | --- | --- |
| Did the lab reproduce the case? | Original shader A vs captured production output P | Exact R8 equality for SL1. Any mismatch invalidates the experiment. |
| Did the algorithm improve the image? | A and B independently vs the same trusted target Q | Report both errors and the change per region. A smaller B−A difference only establishes similarity. |
| Will a player see a regression? | Matched live A/B through lighting, post-processing and camera motion | Inspect final frames, worst crops and motion. Keep this verdict pending during isolated replay. |

**Choose Q before seeing B.** For a behavior-preserving edit, require exact
AO codes and use the reviewed production image as the preservation target.
For an intended visual fix, use analytic fixtures and an independently
reviewed reference for the same effect, pose, exposure and resolution.
Record its hash, generation method and limitations. A higher-sample AO
estimate can be a diagnostic. It needs validation against known cases before
serving as a target. A beauty render with different lighting cannot stand
in for an AO visibility field. With only P, report drift and leave the
quality-improvement claim `unverified`.

### First quality suite

**Control case.** Erase a 2×200 contact line from a white 1280×720 AO field.
Only 400 pixels change. Full-frame PSNR is 45.63 dB despite contact contrast
falling from 64 R8 levels to zero. The local check must reject this result.
See the [synthetic calculation](../../../.spec/journal/2026-12-12-render-shader-lab.md#quality-control).

Use the actual [R7 actors](../../../asset/level/r7_raster_fixture.level) and
[AO acceptance criteria](R7.md#r71--spatial-ssao-and-ambient-diffuse-integration).
Define masks on the baseline geometry or fixed reference, register them in
native pixel coordinates and reuse them for both arms. Include a small set
of synthetic input planes to test known values independently of scene capture.

| Fixture or region | What to measure | Defect it must catch |
| --- | --- | --- |
| Constant visibility, identical normals and depth | Every output code equals the input, including corners. Background depth returns 255. | Bias, border loss and inverted visibility |
| Concave wall/floor seam vs adjacent flat floor | Contact contrast = mean flat visibility minus mean seam visibility. Record signed deviation from Q and planar darkening separately. | A white or overblurred result can erase all contact detail |
| Thin occluder, sphere and interior depth steps | Error p95 and maximum in a two-pixel band on each side, gradient error and contrast retention | Halos, foreground leaks and softened edges hidden by global averages |
| Material AO stone | Check ambient diffuse response and AO-off parity. Protect direct, emissive and material-controlled specular in controlled lighting cases. | Double darkening and changes outside the intended lighting term |
| Camera translation, return and moving sphere | Per-pose error, edge retention, motion residual and disocclusion crops in final color | Shimmer, trails and blur that a static result cannot reveal |

Use pre-authored regions for interior boundaries where the sky mask misses
depth jumps. The [lighting consumer](../../../asset/shader/deferred_lighting.frag)
uses `min(material_ao, screen_ao)` for diffuse ambient light. A material can
therefore hide an AO error in final color. Check both the scalar pass and
`scene_color`. Freeze lighting, exposure, post-processing, jitter sequence,
resolution, residency and initial history. Verify frame IDs. Use independent
live runs with identical pre-roll for motion, outside the frozen single-frame
slot. After integration, compare textured Sponza as a second scene.

Report full-frame and foreground SSIM/PSNR using the existing
[image comparison convention](../../../tools/validation/cluster_geometry/cg4_quality.py)
on identical-size display RGB. Also decode the recorded transfer function
for linear display luminance error and gradient RMS by region. For motion,
compare each pose with its matched reference. On valid corresponding surfaces
measure RMS of the change in the error signal between consecutive poses
after reprojection. Score newly visible pixels separately. Missing matches
leave motion unverified. Reuse the [R7 frame matching and blur control](../../../tools/validation/r7/conveyor_reference_metrics.py)
method. Its conveyor-specific masks and thresholds stay with that fixture.

**Calibrate before optimizing.** Run A/A and a reviewed acceptable control.
Set per-region limits above measured repeatability noise and within reviewed
visual tolerance. If those bounds overlap ambiguously, improve the test.
Deliberately blur the reference, remove contact AO and inject a one-frame
flicker. Each must fail its corresponding check. A visual fix must improve
its stated metric beyond noise and satisfy every protected region. A quality
tradeoff requires explicit limits. No global score can waive a local failure.
Return the worst pose and region, side-by-side A/B/Q crops at native scale
and a signed difference heatmap with a fixed scale. Require visual review
for subjective changes. When comparing multiple passing variants, retain the
quality/cost Pareto frontier so a model can see which choices are dominated.

## What a model can inspect today

Use the running engine's [command registry](../../command/agent_transport.md)
through MCP. `pipeline_runtime("status", {"runtime":true})` gives the accepted
renderer context, root, revision, epoch and extent. Check `output_accepted` and
effective mode via `stats`. The following are existing command names and
argument objects. Substitute the returned `data.graph.snapshot_token` for T.

```json
[
  {"command":"render.graph.capabilities","arguments":{}},
  {"command":"render.graph.snapshot","arguments":{"pass_id":"raster/ssao/ssao_filter","outcome":"executed"}},
  {"command":"render.graph.pass","arguments":{"token":"T","id":"raster/ssao/ssao_filter"}},
  {"command":"render.graph.explain","arguments":{"token":"T","id":"raster/ssao/ssao_filter"}}
]
```

Follow `uses` into `render.graph.resource` with the same token. Use the
[pipeline workflow](../render_graph/agent_workflow.md) to locate the owning
fragment and consumers. A snapshot can describe a historical execution.
It pins CPU metadata only. Its `gpu.ms`, `cpu.record_ms`, emitted work and
dependency witnesses help choose an experiment. A single frame cannot rank
optimizations reliably. [RG4](../render_graph/activation.md) currently trials
a renderer generation with pinned shader assets. It provides no frozen pixels
or general shader replacement.

## Slot contract

A slot is one typed operation between immutable inputs and a private output.
A and B are two instances of the same contract. Give each slot a stable ID,
version, owner, source location, supported stages, parameter ranges, allowed
programs, input semantics, binding layout, output format, capability checks,
comparison policy and reasons for ineligibility. Describe these from the
native pass and its prepared program. Reuse the existing
[composition and port rules](../render_graph/declarations.md) for wiring.
Keep candidate choice in a session overlay. Source fragments stay untouched.

The first captured slot selects instance `raster/ssao/ssao_filter`, output port `ao`,
native type `render.ssao_filter` v1. The [SSAO fragment](../../../asset/pipeline/features/ssao/ssao.renderpipeline)
exports this as `filtered`. Two graph inputs expand to three descriptors in
[ScreenSpaceAoPass::RecordFilter](../../../engine/runtime/render/passes/screen_space_ao_pass.cpp).
Slot descriptions must expose both levels.

| Live source | Frozen plane | Fragment interface |
| --- | --- | --- |
| `raw` from `ssao_estimate.ao` | R8_UNORM visibility | set 0, binding 0, `raw_ao` |
| `gbuffer` sampled depth | D32 device depth sampled into RG32F.r | set 0, binding 1, `gbuffer_depth` |
| `gbuffer` color 1 | RGBA16F normal, no remap | set 0, binding 2, `gbuffer_normal` |
| `ao` from the executed filter | R8_UNORM reference | location 0 float for each private result |

Keep the [production program](../../../asset/shader/screen_space_ao_filter.shader),
fullscreen triangle, location 0 UV, three combined 2D samplers, viewport,
orientation, mip 0, single sample and native extent. The filter has no uniform
block. `Scope::Colors(2, true)` is a bit mask for color 1 plus depth. Preserve
the live compound G-buffer contract. Let the AO owner share a narrow
recording operation taking resolved sampled views, sampler and pipeline with
the lab adapter for three separate textures. Reuse `FullscreenPassResources`,
`FrameContext` binding allocation and checked `CommandRecorder` draws.

### Small reusable shader set

The pilot ships the test filter and uses native readback and CPU comparisons
for the other roles below. These GPU utilities remain options for larger
captures or interactive previews.

| Program | Job and constraints |
| --- | --- |
| Copy plane | Typed fullscreen `texelFetch` variants for scalar, depth and normal. Preserve coordinates, raw values and precision. No filtering, color transform or depth linearization. |
| Inspect plane | Channel swizzle, scalar range or normal remap for a preview. The identity path verifies corners and orientation. |
| Test filter | Pin the [production 5×5 shader](../../../asset/shader/screen_space_ao_filter.frag) as A. First run B=A. Then use a prepared radius-one (3×3) variant sharing the same source and layout. Change only the loop bounds. |
| Compare R8 | Sample reference, A and B into RGB of one linear RGBA8_UNORM target. Alpha carries a frozen depth-edge mask. CPU derives numeric errors, worst pixels and an optional amplified heatmap. |

General shaders have their own narrow layouts. A probe that omits bindings
cannot silently replace the production shader. Later, chain compatible slots
by connecting an output to the next typed input through the graph compiler.
Insert conversions explicitly and account for their cost. Reject missing
inputs, cycles, feedback, implicit format changes and unsupported side effects.

## Capture and replay lifetime

[ShaderLabCapture](../../../engine/runtime/render/shader_lab/shader_lab_capture.cpp)
resolves final versions from the actual pass bindings and refuses later
writes. Both backends enqueue native copies after scene recording. Four AO
planes share one frame and submission serial. Copies are asynchronous, but
preparing the three private input textures may synchronously wait on Vulkan.
Depth uses a float readback and RG32F.r upload, which preserves what the
filter needs for this frame when the exact R8 replay gate passes. The CPU depth mask
follows the fullscreen UV orientation. Replay holds 19 logical GPU texture
bytes per pixel, plus CPU reference and depth. Capture reads 14 bytes per
pixel. Both exclude driver overhead. One fixture and one active operation
are allowed. Submission serials protect both the lab targets and the retained
scene used by Editor presentation. Teardown drains pending readbacks.

The following design describes the more general capture path for intermediate
versions, typed copies, diagnostics and additional shaders. It remains future work.

1. **Resolve.** Begin from a live, executed, supported instance. Resolve
   the exact input/output versions and attachment scopes from
   [CompiledPipeline::Instance](../../../engine/runtime/render/render_graph/pipeline_compiler.h).
   Bind an opaque selection key to the live identity, source closure, shader
   artifact and layout hashes, capability set and chosen planes. Recheck on
   the render thread. An old token cannot request the pixels from an old frame.
2. **Arm one frame.** Compose a separately keyed capture plan using the
   [cluster diagnostics augmentation pattern](../../../engine/runtime/render/cluster_geometry/cluster_gpu_pipeline.cpp).
   Add optional copy passes with exact version reads and private writable
   imports. Root the copies as requested side effects. Compile storage hazards
   so each copy follows its producer and precedes overwrite or recycling.
   Verify the external terminal stays last and presentation has no success
   dependency on the copies. Preserve the ordinary plan when idle or rejected.
3. **Freeze.** Run only on a successful matching frame with SSAO executed
   and path tracing off. Record actual ray-query state independently. Reject
   incomplete writes, failed submission, unsupported sampling/target formats
   and stale requests. Publish one fixture only after GPU completion of all
   copies. Record the actual frame, plan generation, serial and per-plane
   descriptors. The common recorder lacks a general texture-copy operation.
   The depth plane represents the sampled scalar. Require a value round trip
   and exact filter parity before using this representation on each API.
4. **Replay.** Import fixture planes read-only into a private graph. Lower
   through `CompilePipelineArtifact`, instantiate typed callbacks, bind private
   results and execute with `RenderGraphExecutor`. Export the selected result
   to retain its work. Give A and B independent writable storage. During
   measurement execute one arm per frame. The other arm's last completed result
   remains retained for comparison. The only timed work is the selected pass.
   Check its outcome and prove zero G-buffer, AO estimate, lighting, shadow
   or temporal executions. Keep the accepted image available for presentation.
   Suspend scene rendering and submitted history advancement during the batch.
   Resume through the normal camera/history validity checks.
5. **Compare and release.** Use a separate untimed comparison graph and one
   asynchronous [RGBA8 readback](../../../engine/runtime/graphics/backend/common/render_target_readback.h)
   as in [cluster diagnostics](../../../engine/runtime/render/cluster_geometry/cluster_gpu_selection.cpp).
   Check dimensions, frame and serial. Runtime may write optional PNG previews
   under `save/screenshots/validation/`. Metrics use the returned bytes before
   any display conversion. Save reports separately from preview images.
   Drain on release, cancellation, timeout, resize, revision change or close.
   Ignore late callbacks by session generation. Retire every resource after
   its final referencing submission, including copies, readback and presentation.

Render owns one session per renderer context, including request state, logical
targets and comparison policy. Graphics owns allocation, transitions, submission,
completion and destruction. Never carry graph handles, frame bindings or native
objects into another graph or a command result. Serialize against RG4 mutations
and competing capture requests. Admit one fixture, one in-flight experiment and
one pending readback. Bound attempts, time, report retention and bytes before
allocation. Backpressure includes resources still retiring. At 1280×720 the
seven planes above require `(1+8+8+1+1+1+4) × 921600 = 22,118,400` logical
bytes before readback, alignment or driver overhead. Report the staging budget
separately. Never estimate physical residency from that sum.

## Command loop

Run a scene through the existing engine MCP bridge. Issue the following with
`execute_engine_command`. Each accepted mutation returns a numeric
`data.lab.experiment`. Poll `render.lab.report` with that ID until
`data.lab.terminal` is true before the next mutation. A registry request ID
tracks a different operation. The last 16 reports are kept in memory.

| Command | Arguments and effect |
| --- | --- |
| `render.lab.describe` | No arguments. Returns cases, supported candidates, selection keys, upstream producers in `ao_boundary` and `gi_boundary`, plus up to five measured costs for one frame. |
| `render.lab.run` | Supply just `case_id` for a shader unit, or `fixture` with optional `candidate` and `policy` for A/B. The defaults are `production` and `quick`. |
| `render.lab.freeze` | Pass the current nonempty `selection`. Returns a fixture in the **completed report** only after exact production replay. Enable raster SSAO first. |
| `render.lab.measure_gi` | Pass `gi_selection` as `selection`, with top-left `x`, `y`, `width` and `height`. Reads source and irradiance from one executed `render.ssgi_compose` frame. Up to one million pixels in a region. See the [reduction tool](../../../tools/validation/shader_lab/README.md). |
| `render.lab.report` | Optional `experiment` chooses a report. Omitting it selects the most recent. |
| `render.lab.release` | Pass `fixture` to release an idle fixture or `experiment` to cancel the current operation. Poll that experiment until terminal. |

These are example calls. Replace the selection and numeric IDs with the values
returned by this session. Poll each mutation, including both unit cases.

```json
[
  {"command":"render.lab.describe","arguments":{}},
  {"command":"render.lab.run","arguments":{"case_id":"lighting.directional.normal_incidence"}},
  {"command":"render.lab.report","arguments":{"experiment":1}},
  {"command":"render.lab.run","arguments":{"case_id":"gi.compose.confidence"}},
  {"command":"render.lab.freeze","arguments":{"selection":"<selection>"}},
  {"command":"render.lab.report","arguments":{"experiment":3}},
  {"command":"render.lab.run","arguments":{"fixture":3,"candidate":"production","policy":"quick"}},
  {"command":"render.lab.run","arguments":{"fixture":3,"candidate":"ao.radius1","policy":"quick"}},
  {"command":"render.lab.release","arguments":{"fixture":3}}
]
```

Inspect `state`, `reason`, `passed` and `verdict` separately. Completion describes
execution. `identity` checks the original, `error` measures the candidate,
and `worst` can reveal local changes hidden by the overall p95. Compare
`windows`, `a`, `b` and `reasons`. Quick uses 16 warm-up frames and 8 samples
per arm. Benchmark uses three pairs AB, BA, AB with 16 warm-up frames and
120 samples per arm each. Run a benchmark control on the same fixture first.
Only paired RelWithDebInfo timings can exceed that control's observed noise.
Debug and quick results are diagnostic. Every candidate requires independent
review for final color, motion and full-frame impact.

To select one standalone unit on the Default desktop, build `ShaderLabGpuTest`
and preview the selection first. Replace `DirectionalNormalIncidence` with
`GiComposeConfidence` for the second case.

```powershell
$env:KPENGINE_RUN_SHADER_LAB_GPU_TESTS = '1'
ctest --test-dir build -C Debug -N -R 'ShaderLabGpuTest.DirectionalNormalIncidence/Vulkan'
ctest --test-dir build -C Debug -R 'ShaderLabGpuTest.DirectionalNormalIncidence/Vulkan' --output-on-failure
```

A prepared variant requires no C++ build per run. Later source iteration
needs a fresh Asset snapshot and Resource artifact keyed by exact source and
include bytes, defines, entry, stage, target API, compiler and layout revision.
The [shader processor](../../../engine/runtime/core/resource/shader_processor.cpp)
can reuse an already-ready resource. Never mutate that live resource. Coalesce
identical work and validate new immutable candidates off-thread where safe.
Require real interface checks, pipeline creation and backend link success
before trial. Bound CPU jobs and discard stale results. An incompatible
descriptor, stage or output reports a source diagnostic. Keep production
publication a separate, reviewed operation.

## Metrics and decisions

Use the graph's [metric descriptors](../../../engine/runtime/render/render_graph/render_graph_observation_types.h)
and [observations](../../../engine/runtime/render/render_graph/render_graph_observation.cpp).
Both [Vulkan](../../../engine/runtime/graphics/backend/vulkan/vulkan_backend.cpp)
and [OpenGL](../../../engine/runtime/graphics/backend/opengl/opengl_backend.cpp)
reject a second `PrepareGpuProfileFrame` with `AlreadyPrepared`. A replay
frame has one profiled graph. Route completed queries once at
[RenderSystem](../../../engine/runtime/render/render_system.cpp) to the correct
collector by plan generation, CPU frame, submission serial and pass token.
Associate each with its experiment, arm and window even after switching back
to the live scene. Keep lab frames out of live stats. Track requested, received,
missing and expired samples. Missing or reset values are null with a reason.

| Scope | Required evidence and use |
| --- | --- |
| Live hotspot | Rank executed pass instances by GPU p50 over a matched window. Include p95, execution/reuse counts, CPU recording p50/p95, source, direct consumers and eligibility. Show timed share as summed pass ms divided by summed covered graph scopes on the same complete frames. Label partial coverage. |
| Replay cost | Per arm, GPU pass and CPU record/total p50/p95 in ms, draw and binding counts, output pixels, valid sample count. Show B minus A in ms and percent of A when A > 0. Negative means cheaper. Include peak logical bytes and readback bytes. |
| Fidelity | For each R8 code compute `abs(A−reference)` and `abs(B−A)`. Report mean, p95, maximum, changed/total pixels, changed edge pixels/edge count and worst coordinates with all three values. An empty region has no score. |
| Rendering quality | Include target hash and provenance, A vs Q, B vs Q and deltas for each [protected region](#first-quality-suite). Return separate states for isolated quality, final color and motion. Include failed checks and the worst crops. |
| Iteration latency | Separately time freeze request to fixture ready, shader preparation, pipeline creation, warm-up, measured execution, readback, comparison and request to verdict. Include cache hits and rejection reason. |
| Live confirmation | Report matched pass, graph scope sum, frame time, CPU and memory distributions plus final image error with the candidate integrated and Lab disabled. Timed scope sum cannot establish frame latency. |

The edge mask marks pixels whose center and any in-bounds four-neighbor
differ in foreground classification using the production depth cutoff
`0.999999`. This catches silhouette leaks even if most pixels are sky.
Use fixed regions for interior detail. Predeclare comparison regions and
tolerances on the fixture. HDR extensions require linear float comparisons,
absolute/relative tolerances and nonfinite counts before tone mapping.

### Two measurement policies

- **Quick** follows the [ssao-raster recipe](../../../engine/runtime/pipeline_workflow/pipeline_validation.cpp)
  at startup camera, 1280×720 on `level/r7_raster_fixture.level`. Explicitly
  enable SSAO, verify a nontrivial raw input and the executed filter, then
  wait for settled residency. The [older R7 baseline](../../../tools/validation/r7/raster_fixture.json)
  uses another extent with effects off. Require exact replay before trials.
  Run 16 warm-up frames and 8 samples per arm, then compare retained results.
  Return a diagnostic with coverage. Eight samples are insufficient for a
  performance verdict.
- **Benchmark** uses a rebuilt RelWithDebInfo binary. The default is
  three paired windows alternating AB, BA, AB, each arm with 16 warm-up and
  120 measured frames. Repeat with A/A first. Freeze the noise floor as the
  largest absolute paired A/A median difference. A calibrated lower bound
  from timer resolution remains pending. Use the same [profile window](../../../engine/runtime/render/render_profile.cpp)
  percentile convention on complete arm-specific samples. Reject changed
  conditions, partial windows and unstable controls. Exclude compilation,
  capture, readback, previews, builds and tests from timed windows.

Record commit and working tree, binary, shader and graph revisions, fixture,
camera, viewport, API, device/driver, validation, actual RT mode, residency,
seed, warm-up, sample window and arm order. Compare only matched runs. Use
a bounded timeout if timestamps never arrive. A replay measures repeated
access to frozen textures. Verify cache and bandwidth effects in the live
pipeline before making a performance claim.

### Machine-readable verdict

A future extended report would also include intent, calibrated limits and
links to final-color and motion evidence. The following **synthetic excerpt** shows why the model
should inspect an edge even when a shader runs faster.

```json
{
  "schema": "render.lab.v1",
  "fixture": "example-only",
  "arms": {"a": "production-5x5", "b": "example-edit"},
  "intent": "equivalent",
  "policy": "quick",
  "samples": {"requested_per_arm": 8, "a": 8, "b": 8},
  "gpu_p50_ms": {"a": 0.40, "b": 0.32, "delta": -0.08, "percent": -20},
  "cpu_record_p50_ms": {"a": 0.02, "b": 0.02, "delta": 0},
  "logical_peak_bytes": 22118400,
  "identity_max_code": 0,
  "error": {"max_code": 6, "changed": 24, "pixels": 921600, "edge_changed": 20, "edge_pixels": 800},
  "worst": {"x": 317, "y": 203, "reference": 211, "a": 211, "b": 205},
  "limits": {"max_code": 0},
  "quality": {"preservation": "failed", "worst_region": "thin_occluder",
              "target_error": null, "final_color": "pending", "motion": "pending"},
  "performance": "diagnostic_only",
  "verdict": "reject",
  "reasons": ["edge_error", "equivalence_failed"],
  "evidence": ["example-only/diff"]
}
```

Apply these rules to frozen A/B comparisons. Unit cases have their own
assertions and reduced scenes retain their reproduction status. Never combine
fidelity and speed into one score.

1. **Invalid experiment** if capture or isolation failed, A differs by even
   one R8 code from the live reference, or identities changed. Fix replay first.
2. **Reject** an incompatible candidate or a hard image, CPU, memory or tail
   budget violation. Equivalent output requires zero pixel differences by
   default. A smaller kernel is an explicit quality tradeoff. Without agreed
   quality limits it stays descriptive and requires review.
3. **Inconclusive** for missing required isolated evidence, quick-only timings
   or a claimed gain within noise. For speed optimizations require every paired
   GPU median saving to exceed both the measured floor and the predeclared
   minimum benefit. For a visual fix require a measured target-quality gain
   within its CPU, GPU and memory budgets. A fix need not be faster.
4. **Verify live** is the strongest positive sandbox result. Repeat on the
   real producer and consumers under [RG7](../render_graph/.plan/RG7.md).
   No command automatically changes a production shader or pipeline default.

## Reference and scope

At Falcor revision `759aad033ff610fb0d82c74f7e0a508d0096d5f2`,
[MinimalPathTracer.py](https://github.com/NVIDIAGameWorks/Falcor/blob/759aad033ff610fb0d82c74f7e0a508d0096d5f2/scripts/MinimalPathTracer.py)
connects named ports and selects an output.
[RenderGraph.h](https://github.com/NVIDIAGameWorks/Falcor/blob/759aad033ff610fb0d82c74f7e0a508d0096d5f2/Source/Falcor/RenderGraph/RenderGraph.h)
exposes external inputs and marked outputs.
[GPUUnitTestContext](https://github.com/NVIDIAGameWorks/Falcor/blob/759aad033ff610fb0d82c74f7e0a508d0096d5f2/Source/Falcor/Testing/UnitTest.h)
pairs compute execution with typed result reads. Adopt named boundaries and
testable results here. KimPeanut needs its own sampled-plane adapter, checked
raster execution, asynchronous completion and submission-safe retirement.

Leave arbitrary subgraphs, compute, saved fixtures, temporal sequences,
ray tracing and a dedicated UI for later consumers. Full lighting capture
requires [all lighting inputs](../../../engine/runtime/render/passes/deferred_lighting_pass.h),
cluster buffers, camera and shadow data, environment and native HDR comparison.
A screenshot alone cannot certify that case.
