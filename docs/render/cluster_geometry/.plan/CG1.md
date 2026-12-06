# CG1 — Offline Compatible Hierarchy and CPU Product

- Status: complete (2026-12-06); CPU product and dense cook/cache evidence recorded. Dependencies: [CG0](CG0.md).
- Owners: Asset source identity/loading; Resource cooking and CPU validation.
- Exit status: [roadmap](../TODO.md); source basis: [references](../references.md).

## Concrete outcome and placement

Add a focused CPU cluster processor and private meshoptimizer adapter beside
existing Resource processors. Consume `data::MeshData` from existing decoding.
Use upstream pinned `demo/clusterlod.h` as the initial algorithm adapter
candidate, subject to CG0 license/build verification; do not copy NVIDIA's
modified version or expose third-party types. Keep loader/cache identity with
Asset/Resource. No Render/GPU dependency is permitted.

## Plan

1. Validate finite vertices/attributes, triangle indices, section ranges,
   triangle-list topology, checked size bounds, and supported layouts. Preserve
   source section/material identity. Lock incident vertices of nonmanifold fans
   and repeated-index triangles; keep those original triangles without repair.
   Empty valid input yields an explicit empty product; invalid input cannot
   publish a partially cooked hierarchy.
2. Form section-local clusters with initial max 128 triangles/128 vertices,
   group target 16, simplification target ratio 0.5. Lock section boundaries and
   attribute seams. Preserve connectivity without welding coincident unrelated
   sheets. Repartition across previous interior group borders at later levels.
3. Keep source vertices/attributes immutable and use index-only simplification.
   Disable vertex updates, sloppy fallback, border dilation, and quantization.
   If strict settings stall, emit terminal groups, including multiple terminals
   at different levels; do not force a single root or remove difficult geometry.
4. Capture each output group's clusters, generating-group links and transition
   bounds/error immediately in the adapter callback. Do not retain callback
   spans/pointers. Build engine-owned immutable records and a BVH forest over
   groups. Separate tight cluster culling bounds from inherited LOD bounds.
5. Validate acyclicity/level direction, one containing group per cluster,
   original/terminal sentinels, range containment, monotonic transition spheres
   and errors, and section-border compatibility. Validate exact full-detail
   source triangle coverage with the fixture oracle; simplification quality
   additionally requires geometric/image checks, not original triangle IDs.
6. Serialize explicit little-endian fixed-width records with checked offsets,
   payload hash, schema/source/settings/dependency identity. Never dump C++
   vectors/struct padding. Reject truncation, overlapping sections, bad links,
   integer overflow, incompatible vertex layouts, or unknown required versions.
7. Add an explicit offline cook/cache operation through the existing tool/import
   entry point chosen at CG0. Cache writes are transactional; retain last good
   products. Runtime preparation loads ready products, never invokes cooking
   during a render frame. Document the actual command once it exists.

## TODO and acceptance

- [x] Pin dependency/build arrangement and record added target edges.
- [x] Implement strict source admission and seam/border policy.
- [x] Implement Resource adapter, DAG records, and search forest.
- [x] Implement product validator, cache identity, transactional writer/reader.
- [x] Wire explicit offline cook operation and document it in [usage](../usage.md).
- [x] Add `ClusterCooker`/`ClusterProduct` tests for deterministic recook, mixed
  boundaries, disconnected sheets, terminal stalls, malformed/truncated products,
  callback-data lifetime, and configuration/cache invalidation.
- [x] Record cook wall time, peak CPU memory, and exact product/source bytes for
  the frozen dense fixture; enforce policy bounds without silent truncation.

Validation: build affected Resource/Asset/tool targets; add a focused cooker test
target only if existing `ResourceUnitTest` wiring cannot isolate it. Preview
then run new cooker/product and direct decoder/cache consumer cases. No engine
launch is needed for the pure CPU product; image/cut correctness follows in CG3.

## Landed CPU boundary

`ClusterGeometry` is a focused Resource static target, independent of the
existing shader-oriented `Resource` target. Public records live in
`resource/cluster_geometry.h`; the pinned demo implementation exists in exactly
one private translation unit. `ClusterGeometry -> Data/AssetProduct` reuses
canonical vertices and SHA-256; its private dependency is `KP::Meshoptimizer`.
`AssetImport -> ClusterGeometry` adds explicit offline decode/cache publication;
`KimPeanutAssetTool` and `ClusterGeometryTest` are the current consumers. Runtime
Asset loading and Render acquire no cooking call or meshoptimizer include.

The value-owned CPU records are logical records, not native GPU structs. The
serialized 64/48/48-byte table strides include explicit reserved bytes. CG3 must
repack/upload that ABI; it must not upload these logical structs by `sizeof`.
Search roots cover each section/LOD level with a deterministic binary spatial
BVH. Terminal ancestry is propagated in node flags, with finite error values.
Full-detail rescue indices reuse contiguous original-cluster ranges; original
triangle order can change, while oriented triangle/material coverage is exact.
Conventional fallback continues to retain the original mesh path.

Cache entries live under `save/cluster_geometry/<fingerprint>.cgeo` by default.
Identity includes source-package and canonical decoded geometry/admission flags,
all cook settings, and the pinned adapter revision. The product reader validates
size/table bounds and payload SHA before allocating decoded tables, then validates
links, ownership, levels, spheres/errors, material/section containment and roots.
Offline full-detail coverage additionally compares the source triangle multiset.
Asset owns same-directory staging and immutable hard-link publication. Existing
valid winners must match the canonical bytes; corrupt collisions fail without
replacing the old file. No SQLite/archive index change is needed.

## Acceptance evidence

[CG1 journal](../../../../.spec/journal/2026-12-06-render-cg1.md) and
[recorded cook](../../../../tools/validation/cluster_geometry/cg1_cook.json): original
Animals retains all 8,267,234 source triangles and 4,135,547 vertices. It produces
135,183 clusters, 8,257 groups, 16,424 search nodes, 16 LOD levels and eight
terminal groups. Canonical product is 439,697,048 bytes (419.3 MiB), within the
512 MiB cap. Source geometry payload is 330,797,536 bytes; package files total
189,067,254 bytes. On i7-12800HX, rebuilt RelWithDebInfo cold end-to-end wall time
was 101.613 s (84.322 s cook/validation/publication), peak process working set
1,719,865,344 bytes. One verified cache load reused the same key/product in
25.933 s including decode/fingerprinting (9.419 s read/validation). These are
single offline observations, not rendering-performance or coarse-image claims.
Eleven focused Debug cases pass; final publication-lifetime check also passes.
