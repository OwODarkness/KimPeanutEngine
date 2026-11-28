# Render Graph Analysis and Completion Architecture

- Status: RG1 current-consumer implementation complete; scoped checks passed;
  broad acceptance open. RG2--RG8 proposed. Analysis/planning recorded 2026-11-28.
- Owner: Render; Asset/Resource, Graphics and Runtime retain their boundaries.
- Parent TODO: [render graph roadmap](../../docs/render/render_graph/TODO.md).
- Entry: [completion overview](../../docs/render/render_graph/overview.md).

## Objective and current state

Complete the main graph contracts, make supported pipeline composition editable
outside C++ without rebuilding the executable, and let the framework schedule
draws and expose verified strategies, including clustered local lighting.
The initial task produced Markdown only. The user authorized RG1 source
implementation on 2026-11-28; later components remain proposed.

The inspected baseline is `6c66fda` plus unrelated Editor/Audio working changes.
[RG0](../../docs/render/render_graph/.review/RG0.md) owns current-state evidence.
New declarative, agent and optimizer interfaces described here do not exist yet.

## Scope

- Reuse graph builder/compiler, frame cursor, executor, bindings and pass owners.
- Cover pipeline artifacts, native pass contracts, semantic compilation,
  activation, inspection and draw/light optimization evidence.
- RG1 extends affected R5.2/R5.3 correctness/lifecycle work. Existing R4/R5/R6/R7
  gates retain their own acceptance authority.
- RG0--RG8 are new program IDs, not renamings of historical stages or blanket
  authorization to reopen R3.7 extensions.
- RG1 source, targeted builds/tests and required visible runtime validation are
  now authorized. RG2--RG8 implementation and commits remain outside this stage.

## Ownership and reuse record

| Operation | Candidates inspected | Placement and reason |
| --- | --- | --- |
| Architecture/navigation | Render/graph overview, PLANS/TODO, R3 and R5 plans | Existing graph docs; one overview and linked component plans |
| Findings | Compiler/frame/executor/bindings, pass owners and tests | `.review/RG0.md`; facts separate from desired behavior |
| Declaration ingestion | Asset loaders/registry and prepared catalog | Asset/Resource prepare CPU input; Render validates pass semantics |
| Draw optimization | SceneDrawListBuilder, SceneDrawRecorder, RenderSubmissionExecutor | Extend existing Render owners and preserve submission consumers |
| Light assignment | LightWorld, LightGpuFrameData, DeferredLightingPass, RHI bindings | Render lighting policy; Graphics buffer/command ownership |
| Agent control | Runtime command registry and performance provider | Existing transport and immutable observations; no Editor dependency |

The pre-edit placement check ran against the existing affected documentation
with `RenderGraphPassContext|SceneDrawListBuilder|BuildLightGpuFrameData`.
It passed with zero scoped source files; it does not prove source placement
or GPU lifetime correctness.

## Invariants

1. One compiled graph governs cross-pass ordering and hazards.
2. Logical content dependencies and physical storage ordering are distinguished.
3. Failed required output cannot become accepted history or a successful export.
4. GPU allocation, native synchronization and retirement remain Graphics-owned.
5. External data selects registered behavior and cannot invent native state.
6. A frame pins coherent pipeline, scene, shader and parameter revisions.
7. Draw transformations preserve ordering, transparency, picking, motion and shadows.
8. Clustering preserves contributing lights; overflow invokes a correct fallback.
9. Agent observations are immutable/revision-addressed; activation is queued.
10. Debug validation checks correctness; matched RelWithDebInfo runs assess performance.
11. Baseline measurement derives from graph instances/lifecycle and auto-extends
    with topology; UI and exports do not maintain separate pass catalogs.

## Stages and acceptance

The [roadmap](../../docs/render/render_graph/TODO.md) owns stage status and
dependencies; RG1--RG8 own concrete implementation plans.

- [x] Source analysis distinguishes implemented, proposed and unverified behavior.
- [x] Overview covers the three goals without concrete implementation steps.
- [x] Every component has owners, steps, validation, risks and exit criteria.
- [x] Planning is Markdown only and integrated into existing navigation.
- [ ] RG1 closes foundation correctness and affected R5 gates.
- [ ] RG2 automatically measures new graph instances and explains active plans/failures.
- [ ] RG3/RG4 composition edits activate without C++ rebuild and recover safely.
- [ ] RG5 verifies automatic draw batching on a real repeated-object workload.
- [ ] RG6 verifies light assignment, fallback and workload-specific performance.
- [ ] RG7 produces reproducible strategy experiments with applicability evidence.
- [ ] RG8 closes runtime, visual, lifetime and performance acceptance.

RG1 current-consumer implementation and scoped correctness are complete; its
full exit checkbox stays open for the explicit gates in the
[RG1 review](../../docs/render/render_graph/.review/RG1.md). Subsequent stages
remain proposed. The [journal](../journal/2026-11-28-render-graph-rg1.md) separates
successful checks, corrected failures and unverified paths.

## Validation and risks

The initial planning task was L0. Authorized RG1 implementation uses scoped L4
integration: affected targets and direct consumer contracts, visible Vulkan Debug
validation / OpenGL rendering, capture/poll and lifecycle/failure recovery.
The [RG1 journal](../journal/2026-11-28-render-graph-rg1.md) records actual checks,
corrections and remaining acceptance. Follow the
[validation matrix](../../docs/validation_matrix.md) and component plans.

Strict JSON is a proposed initial format, not a shipped schema. Storage-buffer,
compute and indirect contracts need actual RHI work. Batching/clustering can
regress some workloads. Imported mutable resources complicate rollback; RG4
must prove isolation and retention rather than only swap a graph pointer.
