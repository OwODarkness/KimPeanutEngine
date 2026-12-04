# Render Graph TODO

## Completion program

**2026-12-04: RG1 implemented and scoped correctness verified; broader acceptance
open. RG2 current-consumer measurement/inspection implemented; RG3 production declaration
migration verified; RG4 scoped native transactions verified; RG5 bounded G-buffer
instancing and RG6 CPU clustered lighting verified; RG7--RG8 proposed.**
Entry: [overview](overview.md), [architecture](PLANS.md),
[spec](../../../.spec/specs/render-graph-completion.md),
[planning journal](../../../.spec/journal/2026-11-28-render-graph-completion.md).

| ID | Status | Deliverable / acceptance |
| --- | --- | --- |
| [RG0](.review/RG0.md) | Baseline analysis retained | RG1 corrects F1--F6 and F7 requirement/error paths; measurement/inspection gaps remain |
| [RG1](.plan/RG1.md) | Implemented; scoped checks passed; full exit open | Dependencies, storage, stage intent, checked recording, submitted caches and lease cleanup; [review](.review/RG1.md), [evidence](../../../.spec/journal/2026-11-28-render-graph-rg1.md) |
| [RG2](.plan/RG2.md) | Implemented core; extended provider/authoring gates open | Automatic metrics and immutable inspection, including one-frame outcome retention; [review](.review/RG2.md), [evidence](../../../.spec/journal/2026-11-29-render-graph-rg2.md) |
| [RG3](.plan/RG3.md) | Production migration and modular authoring verified; warm loop open | Required external authority, 17 native contracts and scoped parity/restart evidence; [contract](../../../.spec/specs/render-graph-rg3.md), [evidence](../../../.spec/journal/2026-11-29-render-graph-rg3.md). RG3.5 is accepted; continue through RG3.6; precise edge witnesses/content ABI provenance remain partial |
| [RG3.5](.plan/RG3.5.md) | Implemented; scoped correctness verified | Explicit renderer/test root selection, feature-owned typed fragments, immutable dependency bundles, qualified source maps and production migration; [review](.review/RG3.5.md), [evidence](../../../.spec/journal/2026-11-29-render-graph-rg3.5.md) |
| [RG3.6](.plan/RG3.6.md) | CPU workflow verified; scoped GPU trials supplied by RG4 | Offline discovery/impact, exact-input reuse, bounded checks, revisioned overlays/tickets and shared CLI/MCP CPU recipes; [usage](agent_workflow.md), [review](.review/RG3.6.md). Automated recipe capture and matched end-to-end latency acceptance remain open |
| [RG4](.plan/RG4.md) | Implemented; scoped checks passed | Isolated activation, bounded trials, rollback and serial retirement; 20 warm GPU edits, Vulkan/OpenGL, PT and Sponza evidence. Broader provider/shader stress and finer owner reuse remain open. [usage](activation.md), [evidence](../../../.spec/journal/2026-11-29-render-graph-rg4.md) |
| [RG5](.plan/RG5.md) | Implemented; scoped correctness/performance verified | Bounded opaque G-buffer instancing, exact state admission, scalar reservation/fallback and metrics; Vulkan/OpenGL image parity, Vulkan Debug/optimized Sponza RT and matched raster costs. Interactive picking/normal-close checks remain open. [spec](../../../.spec/specs/render-graph-rg5.md), [evidence](../../../.spec/journal/2026-12-03-render-graph-rg5.md) |
| [RG6](.plan/RG6.md) | Implemented; scoped correctness/performance verified | CPU conservative clusters, shared 1,024-light storage ABI, correct overflow/allocation fallback and graph metrics; Vulkan/OpenGL Sponza parity and paired optimized Sponza-259 GPU costs. Moving-workload performance and normal-close checks remain open. [evidence](../../../.spec/journal/2026-12-04-render-graph-rg6.md) |
| [RG7](.plan/RG7.md) | Proposed | Agents enumerate/explain/apply/measure/undo implemented strategies |
| [RG8](.plan/RG8.md) | Proposed | Integrated runtime, visual, lifecycle, no-rebuild and performance acceptance |

Dependency order: complete RG1 first; RG2 schema work may proceed alongside it.
RG3 semantic composition depends on RG1/RG2; RG4 publishes it. RG5/RG6 use
RG1/RG2 and expose controls through RG3/RG4. RG7 consumes executable strategies
and transactions; RG8 closes the combined contract. Async queues, aliasing,
fusion and indirect submission are not prerequisites for this first completion.

Authoring sequence: pilot SSAO/TAA under RG3.5, add RG3.6 discovery/cache/CPU
recipes, then RG4 stateless warm trials and history/AS isolation. Finish the
remaining source extraction against those interfaces. A global JSON split alone
does not close authoring acceptance. Planning evidence:
[2026-11-29 journal](../../../.spec/journal/2026-11-29-render-graph-authoring-plan.md).

RG1 extends affected R5.2/R5.3 contracts without declaring those stages closed.
RG0-F1--F9 remain open until dated resolution evidence is recorded in the review.
The historical ledger below is bounded by RG0's current recheck, including
incomplete command enforcement, unproduced exports and failure/storage/transition gaps.

## Historical foundation snapshot

**Status: R3 complete and closed. R4.2 is complete; R4.3's graph/import slice
is complete, R4.4's scheduled BLAS/TLAS build slice is implemented, R4.5
evidence remains open, and R4.6 Vulkan dispatch is observed with visual and
lifecycle acceptance still open.**
The compiled plan
schedules passes, owns resource state, and declares its transients; R3.7's five
extensions are closed as a gate with recorded unlock criteria. Completed-stage
detail moved to the R3 closeout journal:
[2026-09-18-render-graph-r3-closeout.md](../../../.spec/journal/2026-09-18-render-graph-r3-closeout.md).
Architecture: [PLANS.md](PLANS.md). Completed migration:
[R3](../.plan/R3.md). Next proposed stage: [R4](../.plan/R4.md).
Post-R4.6 executor/binding and failure-semantics work is proposed separately
in the [R5 review](../.review/R5.md) and [R5 plan](../.plan/R5.md); it is not
part of R4.6's visual and lifecycle acceptance.

## Roadmap

- [x] **R3.0 — baseline and design trigger (2026-09-17):** the fixed-window
  Vulkan/OpenGL issue-9.7 baseline recorded the eight-pass schedule, captures,
  pass outcomes, and CPU/GPU timings used as the migration oracle.
- [x] **R3.1 — reference gate and design review:** the pinned Sakura source
  was inspected and the adopt/modify/reject decisions were recorded before
  implementation was authorized. Pre-R3.2 interface decisions closed here. →
  [analysis](sakura_analysis.md), [review](../.review/R3.1.md)
- [x] **R3.2 — pure graph model and compiler:** typed handles, versions,
  imports/exports, pass declarations, deterministic ordering, reachability
  culling, diagnostics, and lifetime intervals; compilation performs no Graphics
  calls. → [journal](../../../.spec/journal/2026-09-17-render-graph-r3-2.md)
- [x] **R3.3 — fixed-schedule compatibility proof:** the eight passes were
  expressed through the graph against the fixed-sequence oracle without changing
  GPU recording. →
  [journal](../../../.spec/journal/2026-09-17-render-graph-r3-3.md)
- [x] **R3.4 — graph-directed raster execution:** passes record from the
  compiled plan, and the fixed sequence, its executor, and the parity
  scaffolding were removed after full parity evidence on both APIs. →
  [review](../.review/R3.4.md),
  [R3.4c journal](../../../.spec/journal/2026-09-17-render-graph-r3-4c.md)
- [x] **R3.5 — portable resource-state plan:** uses carry a portable usage,
  attachment operation, and whole-resource range; compilation emits intents that
  Graphics translates, and the plan is authoritative for resource state. →
  [review](../.review/R3.5.md),
  [journal](../../../.spec/journal/2026-09-18-render-graph-r3-5.md)
- [x] **R3.6 — transient resource ownership:** `SceneHdr` is declared by the
  graph and served by a Graphics-owned pool with serial-quarantined reuse,
  trimmed on resize, reporting identity churn. No aliasing.
- [x] **R3.7 — measured extensions — closed as a gate (2026-09-18).** None
  of the five extensions has a consumer, so building any would be the
  speculative abstraction the stage exists to forbid. Each has an unlock
  criterion in the [R3 plan](../.plan/R3.md); a future stage picks one, names
  its consumer, and plans it as its own work rather than resuming R3.7. Closing
  this box accepts the gate decision; it does not mean the extensions were
  built.
- [x] **R4.0 — ray-tracing consumer and clean-baseline gate (2026-09-19):**
  selected ray-query directional hard-shadow visibility with the existing
  directional shadow-map fallback, made Vulkan validation errors fail
  `GraphicsSmoke`, and recorded the Vulkan/OpenGL raster baseline. The
  attachment-scope work remains a validated raster-baseline change; no RT
  contract was added. → [spec](../../../.spec/specs/render-r4-ray-query-shadow.md),
  [review](../.review/R4.0.md),
  [journal](../../../.spec/journal/2026-09-19-render-graph-r4-0.md)
- [x] **R4.1 — graph correctness prerequisites (2026-09-19):** model
  preserving/update writes as dependencies on prior versions, propagate
  transition/binding failures, replace raster resource ordinals with explicit
  frame bindings, and execute buffer requirements. →
  [spec](../../../.spec/specs/render-r4-1-graph-correctness.md),
  [review](../.review/R4.1.md),
  [journal](../../../.spec/journal/2026-09-19-render-graph-r4-1.md)
- [x] **R4.2 — common Graphics RT contract (2026-09-19):** add API-neutral
  generational AS/RT-pipeline handles, validated build/pipeline/binding/dispatch
  descriptors, effective capability gates, and optional recorder operations
  without enabling a partial backend. →
  [spec](../../../.spec/specs/render-r4-2-graphics-rt-contract.md),
  [review](../.review/R4.2.md),
  [journal](../../../.spec/journal/2026-09-19-render-graph-r4-2.md)
- [x] **R4.3 — graph RT vocabulary and imported-TLAS path (graph slice,
  2026-09-19):** add typed imported AS handles, AS/storage usages, portable
  shader-stage intent, explicit frame-local TLAS binding, and a ray-query graph
  variant. The active backends still select the authored shadow-map fallback
  until a complete native owner advertises the capability. →
  [spec](../../../.spec/specs/render-r4-3-imported-tlas.md),
  [review](../.review/R4.3.md),
  [journal](../../../.spec/journal/2026-09-19-render-graph-r4-3.md)
- [ ] **R4.4–R4.5 — scheduled builds and evidence:** R4.4 supplies the
  frame-stable geometry snapshot, backend buffer-resolution seam, SSA AS
  versions, and separate graph-scheduled BLAS/TLAS build/update passes. R4.5
  now integrates Vulkan ray-query directional visibility through the existing
  deferred-lighting/composite/tone-map/capture path and preserves the OpenGL
  fallback. Dedicated moving-instance, resize, failed-build, retirement, and
  AS/scratch-memory evidence remains before closure. → [R4 plan](../.plan/R4.md),
  [R4.5 journal](../../../.spec/journal/2026-09-20-render-graph-r4-5.md)
- [ ] **R4.6 — dedicated Cornell Box path-tracing validation:** use the full
  RT-pipeline path to generate primary rays, reconstruct hit/material/instance
  data, sample the rectangular emitter, integrate at least one diffuse secondary
  bounce, and progressively accumulate linear HDR output. Compare only after a
  tracked manifest freezes the local `save/cornell_box_ref.jpeg` identity,
  1920×2030 camera/light/exposure/output contract, sample budget, and global
  plus local thresholds. OpenGL reports this validation path unavailable rather
  than substituting raster evidence. Vulkan dispatch, Cornell shading, progressive
  accumulation, and a resize reset are now observed. Failure, reload, repeated
  start/stop, and orderly-close evidence remain open. → [R4 plan](../.plan/R4.md),
  [R4.6 plan](../.plan/R4.6.md),
  [R4.6 spec](../../../.spec/specs/render-r4-6-cornell-path-tracing.md),
  [R4.6 review](../.review/R4.6.md)

## Acceptance ledger

- [x] One declaration is authoritative for pass identity, resource flow, and
  graph execution; manual duplicate ordering is removed after migration.
- [x] The current directional/spot/point shadow, G-buffer, deferred-lighting,
  tone-map, conditional capture, and external Editor behavior is preserved.
- [x] Graph compilation rejects cycles, missing producers, invalid handles,
  ambiguous writes, incompatible usage, and unsafe conditional dependencies
  with useful diagnostics.
- [x] Independent passes use declaration order as a deterministic tie-break.
- [x] Imported resources are never destroyed by the graph; transient physical
  resources remain Graphics-owned and retire only after submitted work is safe.
- [x] Common graph and Graphics contracts contain no Vulkan/OpenGL types.
- [ ] Graph callbacks record only through the common command seam and cannot
  access resources they did not declare. RG1 adds a checked renderer recorder,
  descriptor provenance and explicit retained inputs; runtime acceptance is
  tracked in the RG1 plan. The host presentation callback has a separate contract.
- [x] Compilation is cached while topology/descriptions are unchanged, and
  graph build/compile/execute CPU costs are observable.
- [ ] Raster output and pass metrics match the R3.0 baseline on Vulkan and
  OpenGL within the reviewed comparator/performance policy. Parity is
  behavioural -- every slice captured pixel-identical on both APIs -- and no
  numeric R3.0 comparator exists in the repository, so this is not a numeric
  match and does not claim one.
- [x] Resize, failed begin, required-pass failure, optional capture, orderly
  close, and repeated shutdown preserve current lifecycle behavior.
- [x] R3.7's five extensions are recorded with unlock criteria and were not
  started without a consumer. This is the accepted outcome of the stage, not a
  deferred item.

## Document ownership

This file tracks only the render graph roadmap. Architecture lives in
[PLANS.md](PLANS.md), concrete stage design in [.plan/](../.plan/), formal
reviews in [.review/](../.review/), and dated implementation evidence in
[.spec/journal/](../../../.spec/journal/).

The historical unchecked entries remain acceptance limitations, not a claim that
current source lacks all later R5 implementation. Current findings and completion
work are tracked in RG0--RG8 above. Unlock criteria for the gated extensions stay in the
[R3 plan](../.plan/R3.md); reference engines informed these decisions, but they
do not define this API.
