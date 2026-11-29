# RG2 — Graph-native measurement and inspection

- Authorized: 2026-11-29.
- Design authority: [RG2](../../docs/render/render_graph/.plan/RG2.md).
- Evidence: [journal](../journal/2026-11-29-render-graph-rg2.md).

## Objective and acceptance boundary

Adding, repeating, reordering, disabling, culling or removing an ordinary graph
instance changes its measurement, inspector and command exports automatically.
No profiler enum/list, inspector row, per-pass draw accumulator or startup timing
registration is edited. Native algorithms remain native; declaration hot reload
and candidate transactions remain RG3/RG4 dependencies, not invented RG2 features.

## Ownership/reuse decision

Inspected RenderGraphBuilder/compiler/frame/executor/bindings, DeferredRenderer,
RenderProfileWindow/RenderSystem, Graphics backend query owners/common recorder
counters, the neutral GPU inspector and Runtime statistics provider.

- Compiler retains authored instance metadata, disabled/cull provenance, resources,
  versions, exports and dependency reasons in an immutable catalog. Ordinary native
  declarations get identities/source locations automatically; explicit identities
  support repeated types and stable comparison. User dispatch keys are not timing IDs.
- Executor owns generic per-instance CPU phases, outcomes and emitted-counter
  deltas. Extend existing common recorder counters for native emitted work;
  preparation/recording/teardown, failures and reuse remain distinct.
- Graphics owns bounded native timestamp storage and per-frame mappings tagged
  with originating CPU frame, graph generation and actual submission serial.
  Old mappings remain alive until query completion; OpenGL availability checks
  must never introduce a profiling wait. Capacity/unsupported/ring exhaustion
  are explicit observations rather than missing nodes or zero times.
- A Render collector joins completed CPU frames and delayed GPU results, publishes
  immutable frame/catalog pairs and bounds pending history. Do not label old GPU
  samples with the current polling frame or mix generations.
- Profile summaries, neutral inspector and Runtime exports enumerate the same
  catalog/records and derive totals centrally. Retain global CPU/preparation fields
  and explicit domain metrics; remove fixed RenderProfilePass registration authority.
- Render-owned command adapters expose snapshot/pass/resource/explain/diff/
  capabilities using copied immutable values and bounded snapshot-token retention.
  Engine composition injects its existing published statistics snapshot seam.
  No Render-to-Editor/Runtime-global dependency or native handles in JSON.

Custom metrics use typed descriptors and declared producers. The framework cannot
infer algorithm quality, shader instructions or arbitrary hardware counters.
Resource observations distinguish estimates, actual allocation availability,
physical sharing and retirement/pool information; unsupported values stay absent.

## Invariants and cost policy

- Preserve RG1 ordering, checked recording, submitted-cache and lease contracts.
- Compile/catalog preparation is cached by immutable plan identity. No per-frame
  structural graph validation, source scan or GPU waits for measurement.
- Readiness/generation/bounds checks remain immediate. Bounded record vectors and
  shared immutable catalogs avoid repeated metadata/string copies in the frame path.
- A bounded automatic instance/outcome archive preserves short-lived passes.
  Snapshot tokens pin one original frame/catalog; expired tokens fail explicitly. Native
  authoring/shader provenance unavailable before RG3/RG4 is reported as unavailable.
- Default query capacity and retention limits are explicit in capability output.
  Measurement errors do not become fabricated successful GPU execution.

## Stages

1. Retained compiler catalog and graph-owned observation/metric schema.
2. Generic executor scopes, native work counters and resource descriptions.
3. Dynamic Graphics query mappings, delayed identity and nonblocking retirement.
4. Collector, dynamic summaries, statistics exports and neutral inspector migration.
5. Domain-owned pinned inspection/explanation/diff commands and generated metadata.
6. Scoped tests, Vulkan/OpenGL runtime/visual checks and observation cost evidence.

## Acceptance checks

- [x] A new type and two instances auto-appear; reorder/disable/cull/remove are reflected.
- [x] CPU phases, native work, reused/skipped/failed outcomes and resource links are generic.
- [x] GPU results retain original frame/generation/submission and survive mapping changes.
- [x] Capacity, unsupported timing, delayed/expired results and counter reset are explicit.
- [x] Dynamic totals, summary windows, inspector and JSON consume the same source.
- [x] Custom metrics need no inspector-specific row or export implementation.
- [x] Token consistency/expiry, resource provenance and dependency witnesses are tested.
- [x] No native handles/addresses, rendering mutation or profiling GPU wait in queries.
- [x] Debug Vulkan/OpenGL and canonical textured Sponza captures verify current consumers.
- [x] RelWithDebInfo whole-frame results include collector cost; executor observation
  cost and matched baseline conditions are recorded separately. Collector/export
  costs are not isolated by the executor observation timer.

Validation scope: affected RenderGraph/compiler/frame/executor, RenderProfile,
RenderSystem/RenderPassSchedule and Graphics contracts, new inspection-provider
tests and direct inspector/MCP consumers. Preview CTest selection; no default full
suite. Reuse previous results until relevant behavior changes.
