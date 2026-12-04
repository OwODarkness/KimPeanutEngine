# RG5 — Framework Draw Scheduling and Batching

- Status: bounded G-buffer consumer implemented; scoped correctness/performance verified, 2026-12-03.
- Contract: [spec](../../../../.spec/specs/render-graph-rg5.md),
  [journal](../../../../.spec/journal/2026-12-03-render-graph-rg5.md).
- Parent: [overview](../overview.md), [roadmap](../TODO.md).
- Dependencies: RG1 correctness and RG2 observations. RG3/RG4 enable data-driven
  policy selection; packet work can proceed without waiting for declaration migration.

## Boundary and existing operations

The first implementation uses an explicit `instanced` shader variant with
bounded uniform arrays (64 objects), retaining FrameContext's safe-slot storage.
This avoids a general storage-buffer abstraction before RG6 has its consumer.
G-buffer fragment parameters select instancing and draw policy (0 front-to-back,
1 state grouping, 2 depth buckets of 16 world units). Shader variant presence is
the ABI opt-in; unavailable variants keep scalar recording. Shadow recording
remains scalar for the initial G-buffer proof. See the spec for acceptance.

The visible-section builder can defer its legacy state sort so G-buffer applies
exactly one selected policy. Batch packing preserves the existing object ABI;
FrameContext owns one combined upload and its descriptor ranges. Stable-uniform
unchanged checks compare retained CPU bytes, since mapped upload memory is not
guaranteed host-cached. CPU uploads use the existing retained-input contract;
no GPU-generated buffer or cross-pass producer is introduced.

SceneDrawListBuilder already resolves visible sections and sorts opaque work.
SceneDrawRecorder owns shared per-frame object/material state and records section
draws. RenderSubmissionExecutor interprets ordered generic submissions used by
other consumers. Extend these owners; do not create another unrelated packet
interpreter or reorder external/UI submissions by default.

The graph owns cross-pass scheduling. The draw scheduler owns only explicitly
permitted intra-pass transformations. Graphics encodes the chosen command stream
and reports native counts; it does not infer scene/material batching legality.

## RG5.1 — Define immutable admitted work

Extend SceneDrawItem or a focused sibling packet with stable renderable/section
identity, pipeline+layout+shader revision, geometry/ranges/index type, material
binding signature, per-instance data, bounds and an ordering domain. Keep packet
views retained by a frame owner through recording/submission as required.

The pass declares eligible operations, depth/stencil/blend state, required output
semantics and side effects. FrameContext remains uniform/binding storage owner;
packets do not own arbitrary GPU objects or copy complete material arrays.

Ordering domains initially include opaque reorderable work and strictly ordered
work. Alpha blend, stencil dependencies, shader atomics/storage side effects,
queries and special compositing stay ordered unless a pass proves a narrower
safe transformation. Do not assume that sharing a pipeline makes draws mergeable.

## RG5.2 — Make sorting and compatibility explicit

1. Generate candidates from existing visible-section packets once. Keep current
   CPU frustum filtering and existing spatial-index ownership.
2. Define a total deterministic batch key: pipeline/layout/shader revision,
   material descriptors, geometry/index range, state, primitive semantics,
   draw parameters and ordering domain. Include mirrored-transform/front-face
   compatibility and shader vertex-layout requirements.
3. Explain why adjacent/similar packets cannot merge: material mismatch,
   instance ABI absent, order restriction, capacity or unsupported backend.
4. Offer explicit opaque policies: existing front-to-back, state grouping and
   depth-bucket-plus-state grouping. Avoid redundant full sorts. Select defaults
   only after measured CPU recording versus GPU overdraw comparisons.
5. Treat transparent work according to its declared ordering policy; retain
   stable identity for equal-depth/tie cases and forbid cross-domain movement.

## RG5.3 — Implement one automatic instancing consumer

Start with repeated opaque static meshes sharing geometry, material and pipeline.
Add a versioned Render instance ABI containing current/previous transform,
selection/picking identity and any compatible per-object values. Batch boundaries
must preserve material overrides, motion, shadows and determinant-dependent state.
Split by buffer capacity or incompatible state and retain a scalar fallback.

GPU instance data uses Graphics-owned buffers with explicit frame retention.
Choose and validate common structured-buffer or instanced-vertex input binding
for this consumer; do not assume either is already complete. RG6's general
storage-buffer work may be reused when it is the selected representation.

Fix/gate OpenGL first_instance semantics and publish effective instance/buffer
limits. Do not enable unsupported partial instancing. Issue one DrawIndexed with
instance_count N per accepted group. Report source draws, admitted instances,
batches, split reasons, bytes and actual native draws, including scalar fallback.

Apply the same contract to a shadow consumer only after G-buffer parity. Cache
signatures depend on geometry/transform/material content, not accidental packet
order. No invalid cached-shadow reuse when batch membership changes.

## RG5.4 — Declare generated work to the graph

CPU-produced instance uploads and GPU consumers must have explicit readiness,
usage and retention contracts. Graph-visible mutable buffers get versions and
read/write edges; stable external geometry remains a documented retained read.
An optional future GPU culling pass writes visible-instance/argument buffers,
which the graph orders before consumption. It is not enabled by only sorting
CPU packets or adding a DrawIndirect call.

## RG5.5 — Gate advanced submission

Indirect/multi-draw requires a measured CPU submission bottleneck, shared/common
geometry layout, capability limits, command/count buffer contracts and backend
validation. GPU occlusion requires a conservative visibility oracle, temporal
rules and a no-false-negative policy. Parallel recording needs thread-safe frame
allocation/binding ownership. These are optional successors, not prerequisites
for the first automatic instancing result.

## Validation and exit

Map to SceneDrawList, draw-recorder, submitted-transform-history, RenderSubmission
consumer and Graphics binding/draw contracts. Test eligibility, deterministic
ordering, group splitting, capacity failure and fallback. Existing ordered
submissions must retain behavior. Preview CTest scopes before running them.

Add a repeated-mesh fixture alongside canonical textured Sponza. Inspect both
APIs for geometry, authored materials, selection/picking, moving-object motion,
mirrored transforms, shadow changes and reload. Transparent/ordered fixtures
prove excluded work remains correct. Validate failures through RG1 outcomes.

Measure serially in rebuilt RelWithDebInfo: scalar versus instanced, identical
scene/camera/residency/mode, same transforms and visible work. Record prepare/
sort/upload/record CPU, GPU time, total frame time, native draws and memory.
Freeze numeric tolerances from baseline before enabling a default.

- [x] Compatible repeated draws are automatically grouped without per-object agent edits.
- [x] Native draw reduction and scalar/instance image parity are observed; selection/history identity has recording-contract coverage.
- [x] Ordering restrictions and rejected batches are inspectable through RG2.
- [x] Small/heterogeneous workloads retain correct fallback and acceptable measured cost.

The bounded consumer's evidence is in the journal. Interactive picking and normal
window-close teardown remain unverified because Computer Use denied engine access.
Shadows remain scalar; indirect draws, general storage buffers and GPU culling
remain optional successors. Broader integrated acceptance belongs to RG8.

Risks: packet retention, shader-instance ABI, floating-point/order effects and
overdraw. Fewer draws alone does not establish better frame performance.
