# RG1 — Complete the Main Graph Components

- Status: current-consumer implementation complete, 2026-11-28; scoped correctness
  verified. Broader acceptance gates below remain open.
- Review: [RG1](../.review/RG1.md); [execution evidence](../../../../.spec/journal/2026-11-28-render-graph-rg1.md).
- Parent: [overview](../overview.md), [roadmap](../TODO.md).
- Inputs: [RG0 findings](../.review/RG0.md), [R5.2](../../.plan/R5.2.md), [R5.3](../../.plan/R5.3.md).
- Exit consumer: safe external composition and draw/light producers in RG3--RG6.

## Boundary and reuse

Extend RenderGraphBuilder/CompiledRenderGraph for semantics, RenderGraphFrame
for outcomes, RenderGraphBindings for physical coverage and RenderGraphExecutor
for frame execution. Pass owners retain algorithms, caches and histories.
Graphics retains allocation/state/native barriers/submission retirement.
DeferredRenderer supplies inputs and callbacks, not a second schedule.

## RG1.1 — Preserve dependency meaning

1. Retain compiled edges with producer/consumer stable identities, reason,
   resource/version/range when applicable and declaration provenance.
2. Distinguish content read, preserving update, explicit success prerequisite
   and physical ordering. Explicit DependsOn is a success prerequisite; an
   ordering-only edge must be named separately if a real consumer needs one.
3. Make runtime dependency blocking consume these records. Propagate failed
   outputs through preserving writes and transitive prerequisites; independent
   work may continue. Ordering-only hazards do not manufacture failed content.
4. Reject unproduced exports and unsupported combinations with structured
   diagnostics naming the pass/resource/version and source field.

Regression cases: required and optional producer failure, chained preserving
updates, failed explicit prerequisite, independent continuation, external
terminal, export of unproduced texture/buffer, clear/discard culling.

## RG1.2 — Define content versions and physical storage

1. Describe logical resources with immutable kind, extent/size expressions,
   format/attachment layout, samples, permitted uses and imported ownership.
   Keep native memory types and layouts in Graphics.
2. Use one physical allocation per logical resource as the initial policy.
   All overlapping readers of an old version must precede its overwrite.
3. Add storage anti-dependencies after determining content liveness. Reject
   impossible ordering cycles with a witness identifying the conflicting uses.
   Do not silently materialize a copy or keep a dead producer live.
4. Treat separate logical imports that bind the same physical storage as aliases:
   reject unsupported overlap or account for it during binding validation.
5. Validate attachment format/count, scope masks, load/store/clear semantics,
   depth/color role, samples and resource-kind/usage compatibility. Attachment
   operations must describe actual execution; unsupported MRT overrides fail.

Physical renaming/copy insertion and memory aliasing are later gated strategies.
Resource versions are semantic content identities, not promised allocations.

## RG1.3 — Make synchronization requirements complete

1. Start conservatively by emitting every declared requirement; Graphics can
   elide against physical state. Elision must consider overlapping scopes,
   access hazards and all shader stages, not just equal usage labels.
2. Carry stage/access intent through the common contract. Equal storage-write
   usage can still require a write-after-write barrier. Reject unsupported
   ranges instead of implying mip/layer or byte-range tracking exists.
3. Audit raster, AS build, ray-query fragment consumption and RT dispatch
   stage mappings. Correct the authored ray-query stage intent where necessary.
4. Document imported initial/final state handoff, including failed/aborted frames.
   Backend state reflects recorded/submitted transitions, not optimistic graph
   completion. Test cross-frame reuse and multiple imports of one allocation.

## RG1.4 — Enforce recording and outcome contracts

1. Propagate binding/recording rejection through SceneDrawRecorder and pass
   owners. Declare which unavailable assets may skip a draw; errors after
   admitted required work cannot count as successful recording.
2. Add validation around the common recorder and resource resolution. Validate
   actual binding accesses/ranges against declared views and retained external
   read inputs. Descriptor binding provenance must be available to validation.
3. Remove callback paths that bypass the checked seam. Executor alone owns
   graph attachment brackets, transitions and lease release.
4. Record distinct recorded/reused/failed/skipped outcomes, reasons and actual
   emitted draws. Preserve the first transition/binding failure context.
5. Keep scene transforms, TAA/PT histories and shadow-cache validity submitted-
   success-based. A reused output requires a valid owner-provided signature.

## RG1.5 — Finish allocation and lifecycle contracts

1. Make descriptions and allocation compatibility queryable. Keep logical
   first/last use distinct from GPU-safe retirement serials.
2. Prove non-aliasing transient texture and buffer provisioning, partial-acquire
   rollback, resize, abort and repeated teardown. RG6 supplies the buffer consumer.
3. Define lease ownership and borrowed-view invalidation. Report live, pooled,
   quarantined and peak bytes without equating estimated and native allocation.
4. Preserve eager variant behavior until costs are measured; key future caches
   by canonical definition, conditions, descriptors and pass/shader ABI revisions.
5. Close affected existing R5.2/R5.3 gates with their canonical evidence records.

## Validation and exit

Map changed paths to RenderGraph, frame, binding, executor, pass-recorder and
Graphics contract tests. Preview with `ctest -N -R` before the focused run.
Build RenderGraphTest, RenderPassScheduleTest and affected RenderSystemTest /
GraphicsContractTest targets serially.
Cover all fields through kRenderFrameVariantCount rather than hard-coded 64.

Runtime acceptance requires visible Debug Vulkan with validation, OpenGL parity,
canonical textured Sponza and diagnostic fixtures. Use Runtime commands/capture
and poll; captures stay under `save/screenshots/validation/`. Inject recording,
transition and allocation failures; verify downstream outcomes and subsequent
recovery, resize/reload and safe shutdown. No full suite by default.

- [x] RG0-F1--F6 have regressions and passing fixes; F7 requirement/error paths close.
- [x] Old-version reads, physical aliases and preserving updates are honored or rejected.
- [x] Execution outcomes distinguish recording/reuse/failure and preserve submitted history.
- [ ] Imported/transient lifetime and affected R5 acceptance have runtime evidence.

The last gate is partially evidenced: Sponza Vulkan PT/query and OpenGL raster,
the R7 diagnostic fixture, native smoke, failure/recovery, resize/reload and clean
teardown passed. Full native allocation/submission fault injection, historical
matched R5 image/performance acceptance and Cornell remain open; Cornell's model
is absent from the current asset archive. Transient storage buffers stay gated by
the RG6 consumer. Automatic emitted-work measurements remain RG2's authority.

Risks: physical alias discovery, externally retained descriptors, command
failure after partial recording and backend state recovery. Compilation alone
cannot close these exits. General multi-queue execution remains outside RG1.
