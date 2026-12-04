# RG5 — automatic opaque draw batching

- Status: implemented; scoped correctness/performance verified, 2026-12-03.
- Interactive picking and normal window-close teardown remain unverified; see the journal.
- Parent: [RG5](../../docs/render/render_graph/.plan/RG5.md).

## Objective and boundary

Automatically instance compatible opaque G-buffer sections while preserving
material, geometry, selection, current/previous transforms and object identity.
Keep scalar and ordered consumers intact. Shadow recording remains scalar until
G-buffer parity is established. No indirect draws, GPU culling or general SSBO
binding is needed for the first bounded consumer.

## Ownership and placement

Inspected SceneDrawListBuilder (visible packets/sorting), SceneDrawRecorder
(submitted transform history and recording), RenderResourceResolver (pipeline
variants), FrameContext (safe-slot uniforms/descriptors), native pass parameters
and OpenGL/Vulkan DrawIndexed. Reuse these owners. Batch planning belongs beside
scene draw lists; packing belongs with the recorder; no GPU owner is added.
Placement evidence: `build/rg5-placement-before.log`.

Use an explicitly authored instanced shader-program variant. Its v1 ABI has at
most 64 PerObjectData values and 64 selection vectors in uniform blocks, each
below the portable 16 KiB minimum block size. FrameContext retains uploads and
bindings through its existing safe frame-slot lifecycle. Missing variants,
incompatible state and exhausted batch allocation fall back without dropping
draws. Custom/ordered work is not implicitly admitted by pipeline equality.
The initial instancing path supports frame uniform alignment up to 256 bytes;
larger alignment retains scalar recording. Object and selection subranges share
one allocation, avoiding partial allocation on an exhausted frame arena.

FrameContext retains the last uploaded bytes beside each stable allocation.
Unchanged checks compare this CPU copy, avoiding reads from mapped GPU upload
memory that need not be host-cached. Range replacement forces a fresh upload;
Cleanup releases the CPU copy with the existing allocation/cache lifecycle.
Overlapping WriteFrameBuffer calls invalidate that copy. Stable payloads must
be written through the owning APIs rather than directly mutating their mapped view.

New batch allocations reserve a conservative suffix budget for remaining scalar
object/selection/material records and scalar shadow object records. Existing
stable allocations reuse their slots without reserving them again. This prevents
many short groups from exhausting the arena before fallback can record geometry.
SceneDrawRecorder estimates domain data; FrameContext enforces allocation bounds.

## Invariants and acceptance

- One batch shares exact pipeline/material/mesh/section identities and winding.
- Instance indices are local to a batch; first_instance is zero. OpenGL must
  implement its common first-instance contract rather than silently ignore it.
- Failed submissions do not advance per-object motion history.
- Sorting policies and instancing are explicit G-buffer graph parameters.
- Capacity bounds and fallback/split reasons are observable with actual work.
- Unit/consumer contracts and visible Debug Vulkan/OpenGL establish correctness.
- Matched rebuilt RelWithDebInfo scalar/instanced workloads establish draw and
  CPU/GPU/memory costs; fewer draws alone is not performance acceptance.

## Stages

1. Explicit batching policy, deterministic admission and bounded groups.
2. Native shader variant, per-instance ABI and existing frame-owner integration.
3. Graph parameters/metrics and repeated-mesh correctness fixture.
4. Focused contracts, backend visual/lifecycle checks and matched measurements.
