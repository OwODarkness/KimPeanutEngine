# RG0 — Current Render Graph Analysis

- Date: 2026-11-28.
- Status: baseline analysis retained. [RG1 review](RG1.md) records subsequent
  corrections and evidence; measurement/inspection and broader acceptance remain open.
- Baseline: `6c66fda`, with unrelated Editor/Audio changes preserved.
- Scope: Graphics/Render boundaries, compiler/execution, resources, draw work,
  lighting and agent observability.
- Parent: [overview](../overview.md), [roadmap](../TODO.md), [spec](../../../../.spec/specs/render-graph-completion.md).

## Assessment

The system is a renderer-driven compiled pass graph with typed logical versions,
common recording and Graphics-owned physical resources. Cached topology has
real raster/RT consumers. Before automatic transformations are trustworthy,
dependency meaning, runtime failure, physical storage and observed command
behavior must agree.

Semantic agent inspection, external composition/reload, automatic draw batching
and clustered light assignment are not implemented. These are new components,
not merely missing commands over a complete optimization system.

## Source map and implemented behavior

| Concern | Source | Actual capability and limit |
| --- | --- | --- |
| Declaration | [header](../../../../engine/runtime/render/render_pass_declaration.h), [implementation](../../../../engine/runtime/render/render_pass_declaration.cpp) | Authored entries, typed roles, ten flags; composition remains C++ |
| Compiler | [model](../../../../engine/runtime/render/render_graph/render_graph.h), [compiler](../../../../engine/runtime/render/render_graph/render_graph.cpp) | Typed graph/version identity, deterministic order, culling, diagnostics, lifetimes, requirements |
| Outcomes | [frame cursor](../../../../engine/runtime/render/render_graph/render_graph_frame.cpp) | Renderer/external execution and required/optional outcomes; incomplete prerequisite propagation |
| Binding/execution | [bindings](../../../../engine/runtime/render/render_graph/render_graph_bindings.cpp), [executor](../../../../engine/runtime/render/render_graph/render_graph_executor.cpp) | Typed groups, checked lookup, attachments, profiling and acquisition rollback |
| Physical targets | [Vulkan pool](../../../../engine/runtime/graphics/backend/vulkan/vulkan_transient_target_pool.cpp) | Serial-quarantined reuse; no graph-driven intra-frame aliasing |
| Scene draws | [builder](../../../../engine/runtime/render/render_world/scene_draw_list_builder.cpp), [recorder](../../../../engine/runtime/render/passes/scene_draw_recorder.cpp) | Visibility, sorting and caches; individual section draws |
| Lighting | [ABI](../../../../engine/runtime/render/light/light_gpu_data.h), [packing](../../../../engine/runtime/render/light/light_gpu_data.cpp), [shader](../../../../asset/shader/deferred_lighting.frag) | Fixed 64-light block and fullscreen loop; no cluster lists |
| Common RHI | [commands](../../../../engine/runtime/graphics/backend/common/command_recorder.h), [bindings](../../../../engine/runtime/graphics/backend/common/resource_binding.h) | Raster/RT; no general compute dispatch, indirect draw or storage-buffer binding variant |
| Observation | [performance provider](../../../../engine/runtime/stats/performance_stats_command_provider.cpp) | Stats, pass outcomes and counters; no semantic graph/explanation/strategy interface |

The inspected Render paths do not expose native Vulkan/OpenGL implementation
types. Graphics keeps native SDK dependencies private. Pass-family owners
already exist; a generic shared mutable state bag would weaken that design.

## Findings

### RG0-F1 — Failure propagation omits preserving and explicit prerequisites

Priority: high. Evidence: CPU reproduction and source inspection.
Locations: [frame cursor:223](../../../../engine/runtime/render/render_graph/render_graph_frame.cpp#L223),
[compiled passes:1003](../../../../engine/runtime/render/render_graph/render_graph.cpp#L1003).
Compile adds preserving-write and DependsOn edges, but
RenderGraphFrame::IsBlockedByFailedProducer only checks explicit read uses.
Compiled passes do not retain prerequisite reasons.

```text
Producer writes T.v1; Preserve loads T.v1 and writes T.v2; export T.v2.
Fail Producer -> Preserve outcome is executed.

Prerequisite -> explicit DependsOn -> Dependent side effect.
Fail Prerequisite -> Dependent outcome is executed.
```

A required failure still fails the overall frame. This establishes incorrect
dependent execution/outcomes, not proof of failed-frame presentation.
Owner: compiler/frame cursor, [RG1](../.plan/RG1.md).

### RG0-F2 — Versions do not establish physical overwrite safety

Priority: high. Evidence: CPU schedule and production binding mapping.
Locations: [dependency construction:682](../../../../engine/runtime/render/render_graph/render_graph.cpp#L682),
[physical binding:1110](../../../../engine/runtime/render/deferred_renderer.cpp#L1110).
An explicit old-version reader compiles as
`ProduceV1 -> OverwriteV2 -> ReadOldV1`. Production role binding maps versions
to one physical target. There is no anti-dependency, physical renaming proof
or rejection to protect old contents. Separate content edges from storage
ordering; obsolete content producers need not remain live just for storage
ordering. Owner: [RG1](../.plan/RG1.md).

### RG0-F3 — Exact-scope transition elision misses overlap

Priority: high. Evidence: CPU compilation reproduction.
Location: [transition cache:1084](../../../../engine/runtime/render/render_graph/render_graph.cpp#L1084).
For one imported version, `Sampled(colors=1)`, `TransferSource(whole)`,
`Sampled(colors=1)` emits transition counts `1, 1, 0`. Whole-target use does
not invalidate the cached narrow requirement. The last requirement is omitted;
GPU consequences were not reproduced. Owner: [RG1](../.plan/RG1.md).

### RG0-F4 — Recording rejection can become pass success

Priority: high. Evidence: source inspection; no injected GPU test.
Locations: [draw recorder:311](../../../../engine/runtime/render/passes/scene_draw_recorder.cpp#L311),
[lighting recorder:333](../../../../engine/runtime/render/passes/deferred_lighting_pass.cpp#L333).
SceneDrawRecorder ignores BindPipeline/BindResourceBindings return values.
DeferredLightingPass contains similar unchecked calls. G-buffer work can skip
unsuccessful draws and still report pass success. Required recording failure
must differ from explicitly permitted unavailable content.
Owner: pass/draw recorders, [RG1](../.plan/RG1.md).

### RG0-F5 — Pass checks do not cover all command use

Priority: medium. Evidence: source inspection.
Location: [pass context:47](../../../../engine/runtime/render/render_graph/render_graph_executor.h#L47).
Resolve checks handle and read/write intent but returns a whole RenderTarget
and unrestricted common recorder. Usage, attachment subsets and resources bound
through other paths are incompletely enforced. Shadow recording obtains its
recorder through RenderBackend. Immutable meshes/materials can stay external
only under an explicit retained-read contract. Owner: [RG1](../.plan/RG1.md).

### RG0-F6 — Unproduced export is accepted

Priority: medium. Evidence: CPU reproduction.
Location: [export validation:795](../../../../engine/runtime/render/render_graph/render_graph.cpp#L795).
CreateTexture, ExportTexture and Compile succeeds without a producer/import.
Export validation checks invalid handles/disabled producers but misses this
case. Cover buffers too. Owner: [RG1](../.plan/RG1.md).

### RG0-F7 — Explanations and stage intent lose information

Priority: medium. Evidence: source inspection and CPU stage probe.
Locations: [execution error:188](../../../../engine/runtime/render/render_graph/render_graph_executor.cpp#L188),
[transition cache:1084](../../../../engine/runtime/render/render_graph/render_graph.cpp#L1084).
Renderer transition failure can discard the error string. Cached-output reuse
follows normal success outcomes. Compiled edges, culling reasons and export
provenance are unavailable. A second AS read with changed shader stage emits
no requirement when usage matches; binding also drops stage intent before the
common recorder. Conservative backend barriers may cover current consumers;
this is not independent proof of a native synchronization fault.
Owners: [RG1](../.plan/RG1.md), [RG2](../.plan/RG2.md).

### RG0-F8 — Documentation and coverage lag the implementation

Priority: medium. The previous overview described R3.5/R3.6 as gated, while
the roadmap understated lookup checks implemented during R5.2. R5 runtime and
lifetime acceptance remains open. The 64-variant metadata test exercises six
flags while production has ten. Preserve historical evidence, qualify current
claims and validate all current condition fields.
Locations: [64-variant test:493](../../../../engine/test/unit/render/render_graph_compatibility_test.cpp#L493),
[condition fields:178](../../../../engine/runtime/render/render_pass_declaration.h#L178).

### RG0-F9 — Measurement hooks exist but observation is manually enumerated

Priority: high for automatic observation. Evidence: source inspection; no runtime
timing/overhead test in this follow-up.

The executor brackets recorded work with profiling hooks, including the external
terminal. This is real execution integration. However, DeferredRenderer converts
user_key into RenderProfilePass, measures CPU inside FixedRenderPassId dispatch
and manually accumulates per-pass draws. Snapshots/percentile windows are fixed
arrays. Inspector rows and copied JSON totals cover 13/17 passes; Runtime total
covers 15/17. Inspector naming also misses SSAO estimate/filter, fog and TAA.

Graphics accepts opaque IDs, a useful existing boundary, but startup registration
comes from the fixed Render enum, freezes at initialization and is capped at 64.
An arbitrary new graph instance cannot automatically get a distinct query scope.
Completed GPU results contain only pass ID/duration, losing submission identity.
Transition failures and reuse return before recording hooks; generic per-instance
phase/native-work accounting is absent despite aggregate graph CPU timing.

Locations: [executor hooks:222](../../../../engine/runtime/render/render_graph/render_graph_executor.cpp#L222),
[renderer translation:755](../../../../engine/runtime/render/deferred_renderer.cpp#L755),
[CPU dispatch:797](../../../../engine/runtime/render/deferred_renderer.cpp#L797),
[startup registration:110](../../../../engine/runtime/render/render_system.cpp#L110),
[backend configuration:11](../../../../engine/runtime/graphics/backend/common/render_backend.cpp#L11),
[observation arrays](../../../../engine/runtime/render/render_profile.h),
[inspector lists:54](../../../../engine/runtime/render/editor/gpu_profiler_view.cpp#L54).

The completion target is [RG2.0](../.plan/RG2.md#rg20--derive-measurement-from-the-graph):
derive automatic baseline measurement from graph instances/lifecycle, then let
all inspectors consume it. Optional semantic/hardware metrics need explicit producers.

## Missing capability assessment

| Component | Remaining work | Plan |
| --- | --- | --- |
| Main graph contracts | Resource descriptions, retained edges, storage hazards, synchronization semantics, exports and enforcement | RG1 |
| Measurement and inspection | Graph-derived dynamic metrics, snapshots, explanations, source maps and semantic diffs | RG2 |
| External authoring | Typed declarations and registered native contracts; one composition authority | RG3 |
| Activation | Candidate preparation, compatibility, recovery and retirement | RG4 |
| Draw scheduling | Legal ordering, candidate explanation, instance ABI and automatic batching | RG5 |
| Lighting | Cluster assignment, scalable storage, overflow correctness and fallback | RG6 |
| Strategies | Applicability and reproducible measure/compare/rollback | RG7 |
| Closure | Cross-component runtime, visual, lifetime and performance evidence | RG8 |

Transients are acquired/released together; their computed intervals do not
currently reduce intra-frame storage. Whole-resource mip/layer ranges, one queue,
eager variants and no aliasing are limits, not automatically defects. Each
extension needs a concrete consumer and measurement gate.

Draw sorting and caching exist, but section draws use instance count one.
G-buffer front-to-back ordering trades binding locality for depth efficiency.
OpenGL DrawIndexed ignores first_instance; fix or capability-gate that before
using shared instance-buffer subranges.

LightGpuFrameData clamps to 64 records. Clustering needs a versioned capacity
and storage decision. Comparing 1,000 clustered lights with a 64-light truncated
reference would not establish equivalence.

## Earlier audit validation in this chat

These commands ran before this Markdown planning task:

```powershell
cmake --build build --config Debug --target RenderPassScheduleTest -- /m:1
ctest --test-dir build -C Debug -N -R "RenderGraph(Test|FrameTest|BindingsTest|ExecutorTest|CompatibilityTest)"
ctest --test-dir build -C Debug -R "RenderGraph(Test|FrameTest|BindingsTest|ExecutorTest|CompatibilityTest)" --output-on-failure
```

Build passed; preview selected 49 tests; 49/49 passed. Supplemental CPU probes
of existing sources observed F1/F2/F3/F6 and the F7 stage behavior. All 1,024
production variants compiled with no declared use lacking role metadata.
Metadata coverage does not prove physical binding or GPU correctness.

Temporary probes are under ignored `build/render_graph_audit_20261128/`.
Case descriptions above preserve the evidence without depending on temporary
artifacts. Standalone cl initially lacked STL includes (`cstddef`); GCC probes
succeeded, and normal CMake/MSVC target compilation passed.

No GPU launch, visual comparison or performance sampling ran. Existing R5.2/
R5.3 acceptance and historical injected-frame validation issues remain open.
This documentation task does not rerun the earlier tests.
