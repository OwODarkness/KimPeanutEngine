# CG1 — Offline Compatible Hierarchy and CPU Product

- Status: proposed. Dependencies: [CG0](CG0.md).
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
   source section/material identity and diagnose malformed/nonmanifold content.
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

- [ ] Pin dependency/build arrangement and record added target edges.
- [ ] Implement strict source admission and seam/border policy.
- [ ] Implement Resource adapter, DAG records, and search forest.
- [ ] Implement product validator, cache identity, transactional writer/reader.
- [ ] Wire explicit offline cook operation and document it in [usage](../usage.md).
- [ ] Add `ClusterCooker`/`ClusterProduct` tests for deterministic recook, mixed
  boundaries, disconnected sheets, terminal stalls, malformed/truncated products,
  callback-data lifetime, and configuration/cache invalidation.
- [ ] Record cook wall time, peak CPU memory, and exact product/source bytes for
  the frozen dense fixture; enforce policy bounds without silent truncation.

Validation: build affected Resource/Asset/tool targets; add a focused cooker test
target only if existing `ResourceUnitTest` wiring cannot isolate it. Preview
then run new cooker/product and direct decoder/cache consumer cases. No engine
launch is needed for the pure CPU product; image/cut correctness follows in CG3.
