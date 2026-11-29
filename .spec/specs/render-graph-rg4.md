# RG4 — transactional pipeline generations

- Status: implemented; scoped native transaction correctness verified, 2026-11-29.
- Evidence: [journal](../journal/2026-11-29-render-graph-rg4.md).
- Parent: [RG4](../../docs/render/render_graph/.plan/RG4.md).

## Objective and boundary

Activate immutable RG3.6 candidates without rebuilding or restarting. Render
owns queued generation transactions; Runtime resolves source snapshots and
validated tickets. Each candidate owns a separate DeferredRenderer, including
outputs, temporal history, shadow caches and acceleration structures. Prepared
assets and immutable mesh/material resources remain shared.

## Placement gate

Operation: prepare, trial, accept, restore and retire a renderer generation.
Inspected RenderSystem::QueuePreparedAssetsUpdate (destructive catalog promotion),
DeferredRenderer (native mutable owners), PipelineWorkflow (CPU tickets),
RendererFrameTargets and backend submission serials. Extend those owners;
place transaction state in Render/PipelineActivation, not Runtime or Editor.
RenderSystem retains frame orchestration and selects the presentation renderer.
RuntimePipelineWorkflow forwards only completed immutable CPU candidates.
Placement evidence: build/rg4-placement-before.log.

## Invariants and acceptance

- Candidate recording cannot write accepted outputs, histories or AS objects.
- A frame pins one generation; promotion follows required recording and backend
  submission acceptance, which is distinct from GPU completion.
- Pending requests require context, root and expected active revision; stale or
  incompatible epochs reject/supersede before publication.
- Retain one rollback generation; bound outstanding candidates and retirement.
  Destruction follows completed submission serials, without per-reload WaitIdle.
- Tests run for a bounded frame count and restore the accepted generation.
- GPU-less CLI remains GPU-less; it reports an unattached runtime explicitly.
- File reload uses the same explicit capture/validate/activate path.
- Unsupported shader/source-provider changes reject rather than claiming reload.

Extent changes invalidate retained rollback state directly, even when a caller
does not advance its environment epoch. Retired outputs remain alive through
their latest trial-presentation read and backend completion serial.

Broader provider replacement stress, shader hot reload, automated recipe capture
and matched final-revision startup/performance acceptance remain follow-ups;
this status does not close RG8 integrated acceptance.

## Validation

Focused lifecycle, workflow, command, frame-consumer and backend contract tests.
Visible Debug Vulkan/OpenGL trials cover success, failure, rollback, resize,
repetition and shutdown. Canonical textured Sponza captures verify production
continuity. Matched optimized measurements record activation cost and steady
state separately; no Debug performance acceptance.

## Reference decision

Falcor master RenderGraph.cpp (GitHub blob d30bbb3502bbfa06616934b91260162547c492e3)
was inspected: compile clears mpExe before replacing it and updatePass recreates
pass state in place. Adopt separate compilation/execution and dirty revisions;
do not infer rollback safety from it. KimPeanut retains independent renderer
generations because GPU writes cannot be undone by restoring a graph pointer.
