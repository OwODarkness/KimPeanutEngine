# Shader Sandbox — Overview Plan

- Status: design only; implementation deferred until render graph completion.
- Parent: [Render plans](../PLANS.md), [Render roadmap](../TODO.md#shader-sandbox).
- Prerequisite: [render graph completion program](../render_graph/TODO.md#completion-program),
  including [RG8 integrated acceptance](../render_graph/.plan/RG8.md).

## Purpose and developer workflow

Shader Sandbox captures inputs from a live render graph and replays selected
shaders or passes in isolation for debugging and regression testing. A complex
scene supplies the failing case once; repeated experiments reuse its intermediate
results and the production pass implementation.

For a lighting issue, capture the G-buffer, light data, raster shadow maps,
environment and camera state. Replay lighting into a separate HDR target while
editing its shader or parameters, without running geometry or shadow passes
again. For a downstream issue, capture the lighting output as an input and skip
lighting as well. Only the selected work is repeated.

```text
Live scene and production graph
    -> capture selected pass/subgraph boundary inputs at one frame
    -> immutable sandbox fixture
    -> production pass implementation + candidate shader/parameters
    -> isolated outputs, inspection and assertions
    -> saved regression fixture
    -> validate the fix in the live scene
```

The developer selects work, captures a reproducible case, iterates, records a
test, and returns to the real environment. Editor controls and Runtime commands
should expose the same Render-owned session; neither owns replay correctness.
Passing a sandbox test permits live-scene verification, not automatic publication.

## Dependency gate

Begin implementation only after the existing RG1--RG8 completion program has
accepted evidence in its roadmap, including the RG3.5/RG3.6 authoring work and
RG8 runtime, visual, lifetime and performance gates. RG4 activation alone does
not unlock Shader Sandbox. This feature is a later consumer of the completed
graph and must not expand or delay that program's acceptance criteria.

Before implementation, recheck the accepted graph APIs and write a focused
execution spec and first-stage design. This overview establishes the direction;
it does not freeze C++ interfaces, commands, fixture encoding or editor layout.
Aliasing, async queues and pass fusion remain separately gated extensions, not
extra prerequisites for this feature.

## Architecture and existing integration points

The graph identifies the input boundary of selected work: inputs whose producers
are outside the selection become fixture imports. The sandbox executes the
selected pass or subgraph through existing compilation, binding and execution
contracts, with upstream producers omitted. Dependency declarations must be
supplemented by explicit capture of CPU values and execution state.

| Owner | Responsibility and intended reuse |
| --- | --- |
| Render graph | Dependency closure, resource versions, imported bindings, validation, execution and graph-derived measurements |
| Render Shader Sandbox | Capture selection, fixture semantics, replay eligibility, session state, isolated logical outputs and test results |
| RenderScene / scene coordinator and pass owners | Supply coherent camera, lighting and other scene values; expose complete pass inputs through their existing owners |
| Graphics/RHI | Physical copies/readback/upload, GPU resources, synchronization, completion and safe retirement through neutral contracts |
| Asset/Resource | Saved fixture loading and CPU preparation, shader dependencies and compiled artifacts |
| Runtime / application and Editor | Commands, pending requests, file/export policy and optional inspection UI |

Candidates already inspected include
[`RenderGraphBindings`](../../../engine/runtime/render/render_graph/render_graph_bindings.h),
[`DeferredLightingFrameInputs`](../../../engine/runtime/render/passes/deferred_lighting_pass.h),
[`RenderSceneCoordinator`](../../../engine/runtime/render/render_scene_coordinator.h)
and the [Render Capture service](../render_capture/PLANS.md). Reuse these owners
and the accepted RG4 lifecycle where applicable. A focused sandbox owner is
justified by its fixture/session lifetime; frame orchestration only schedules it.
RenderScene remains responsible for scene state. Screenshot conversion remains
a visualization path; general fixture data needs native precision and metadata.

No second lighting implementation or independent shader compiler is planned.
Shader edits use Asset/Resource preparation and Render pipeline compatibility
checks. RG4 composition trials do not by themselves establish shader hot reload
or replay support. No Runtime-to-Editor or backend-native public dependency is
introduced by this design.

## Fixture and isolation contract

A fixture describes the complete observable inputs to selected work:

- Texture/buffer contents with formats, extents, selected subresources and
  semantic meaning, preserving HDR, depth and packed values.
- CPU inputs, camera matrices, viewport, light/shadow metadata, environment,
  sampler descriptions, parameters and required binding layout.
- Graph/pass identity, shader artifact hashes, defines, dependency/ABI revisions,
  effective feature mode, backend/device capabilities, frame index and RNG seed.
- History or external resource dependencies when the selected operation needs
  them; incomplete capture fails with a specific unsupported/missing-input reason.

Capture must observe one coherent frame at the correct pass boundary. Graph
versions do not imply preserved storage: retaining a logical handle cannot freeze
contents. Order snapshot copies after the required producer and before overwrite
or recycling; mark a fixture ready only after successful recording, submission
and GPU completion. Keep capture requests and extra memory bounded.

The fixture is immutable. Every replay gets separate writable outputs, scratch
resources and any mutable history. Rebuild ephemeral bindings from captured
descriptions; never save live handles or frame-arena pointers as portable data.
GPU retirement follows Graphics submission completion, including cancellation,
failure, resize and shutdown. A failed experiment leaves live rendering and
accepted shader state intact.

An in-process GPU snapshot and a saved fixture have different lifetimes. Saved
fixtures must recreate supported inputs after restart and validate schema,
content integrity and compatibility. Device-specific acceleration structures
need retained dependencies or a rebuild recipe; serializing a TLAS handle is
insufficient. Portability across devices/backends must be declared and tested.

## Proposed delivery sequence

These are overview milestones. Detail each stage only when its prerequisites
are accepted; none is currently authorized for implementation by this plan.

| Milestone | Scope and acceptance |
| --- | --- |
| Eligibility and input contract | Recheck the completed graph; inventory all lighting inputs and side effects; define capture boundary, supported formats, budgets and failure behavior |
| In-process capture/replay | Replay one stateless raster deferred-lighting pass at original resolution using captured G-buffer, light, environment, AO and raster-shadow inputs; reproduce baseline HDR without geometry/shadow execution or live-state mutation |
| Shader iteration and inspection | Prepare compatible candidate shader artifacts, replay the same fixture, inspect HDR/numeric differences and reject invalid candidates without losing the baseline |
| Saved fixtures and regression tests | Export/import a versioned fixture, reproduce after restart, run bounded GPU tests with explicit assertions, and retain results with revision provenance |
| Live-scene verification | Apply the reviewed fix through the accepted production lifecycle, validate canonical scenes and recovery, and retain the fixture as a regression case |

The first replay excludes temporal histories, ray queries, path tracing and
arbitrary scene-dependent draw passes. Support those later through explicit
input/lifetime designs: temporal work may require a frame sequence; ray tracing
requires geometry/material/AS dependencies. Subgraph replay follows the initial
single-pass proof. An independent standalone app is not required for the pilot.

## Validation and completion criteria

Reproduction and correctness are separate checks. Matching the captured output
establishes a faithful replay, including reproduction of the original bug.
Correctness requires expected values, a trusted reference, numerical invariants
or an explicitly reviewed reference image. Set absolute/relative tolerances and
NaN/Inf rules per test; record stochastic seeds and statistical bounds when needed.

- Unchanged production work reproduces captured native-precision output within
  declared tolerance; graph outcomes/counters prove upstream passes were skipped.
- Repeated runs start from identical fixture state and cannot mutate the fixture,
  live outputs, histories or accepted pipeline generation.
- Saved fixtures reproduce after restart; missing data and incompatible
  shader/binding/capability contracts produce actionable failures.
- Allocation/recording failures, cancellation, resize and shutdown preserve
  ownership and retire resources safely without an unbounded memory backlog.
- Debug Vulkan validation and OpenGL checks cover the supported raster scope.
  Use engine MCP first, visible launches outside the execution sandbox and
  task-specific PNG evidence under `save/screenshots/validation/`.
- The final fix passes live canonical textured Sponza checks with settled
  residency, including base-color and scene-color captures and affected consumers.
- Measure iteration cost and memory in rebuilt RelWithDebInfo under matched
  conditions. Separate capture/setup/readback cost from warm replay cost; no
  speedup is assumed from omitted passes alone.

Validate changed targets and direct consumers following the
[validation matrix](../../validation_matrix.md). This overview has documentation
validation only and makes no implementation or runtime acceptance claim.

## Open decisions and references

Defer fixture encoding/storage policy, command/API names, shader reflection
coverage, UI layout and memory limits to the first concrete stage. Capture must
reject undeclared global/bindless dependencies until their closure is supported.
Small pixel regions may need neighborhood data or full-frame coordinates; keep
the pilot at original resolution to avoid changing the failing conditions.

Source inspected for the design discussion:
[Falcor GPUUnitTestContext](https://github.com/NVIDIAGameWorks/Falcor/blob/759aad033ff610fb0d82c74f7e0a508d0096d5f2/Source/Falcor/Testing/UnitTest.h)
provides GPU program/binding/readback test operations;
[RenderDoc replay interfaces](https://github.com/baldurk/renderdoc/blob/158ed13955915eedcdff6f8438b772d9bd3df2a2/renderdoc/api/replay/renderdoc_replay.h)
expose resource readback and shader replacement. Combining these ideas with
KimPeanutEngine's semantic graph contracts is a proposed adaptation, not a claim
that either reference supplies this engine's fixture or isolation contract.
