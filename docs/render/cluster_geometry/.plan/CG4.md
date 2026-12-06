# CG4 — GPU Valid Cut and Indexed Indirect Rasterization

- Status: implemented; native Animals baseline verified. Dependencies: [CG2](CG2.md), [CG3](CG3.md).
- Owner: focused Render cluster-selection pass; graph schedules; Graphics encodes.
- Exit status: [roadmap](../TODO.md).

## Concrete outcome

GPU search selects a spatially varying valid cut and writes bounded indexed
commands. Normal frames perform no CPU cluster traversal, visibility readback,
or one-call-per-selected-cluster submission. Begin with an explicit diagnostic
opaque shader ABI; broader compatibility is [CG5](CG5.md).

## Plan

1. Freeze CPU/GPU packed layouts with explicit offsets/alignment and revision.
   A frame instance entry carries product generation, transform/scale, previous
   transform, stable picking identity, material/bin mappings and command/rescue
   ranges. Admission/scene revisions build stable bin topology outside camera
   selection. Zero/empty scenes produce no stale draws.
2. Declare graph-owned scratch: two traversal queues/counters, group work,
   indirect dispatch arguments, per-bin command ranges/counters, instance error
   flags, rescue arguments, and delayed diagnostic counters. Reset arguments and
   counts explicitly every frame; retained allocation does not imply valid data.
3. Seed per-level BVH roots for every admitted instance. A setup kernel turns
   GPU queue counters into bounded indirect dispatch arguments. Traverse in
   breadth-first dispatches over a CPU-known maximum search depth; barriers
   between dispatches publish queue contents. No persistent kernel or intergroup
   spin-wait is needed. Avoid re-enqueuing DAG ancestry: the forest visits each
   group once while refined-group metadata supplies the second predicate.
4. Evaluate group transition error with the exact CG3 convention. Visit nodes
   only when their conservative metric requires it; on group leaves, evaluate
   each cluster's generating-group predicate before selection. Use the same
   view threshold for every occurrence of a group. Terminal and original cases
   are explicit, not NaN/infinity accidents.
5. Initially run selection without culling for CPU/GPU identity comparisons.
   Then frustum-test selected cluster bounds. Search-node culling is allowed
   only after containment of all represented output geometry is proven; tight
   current-LOD bounds must not remove a generating group's needed coverage.
   No Hi-Z or cone culling is required for core acceptance.
6. Append commands compactly into stable geometry/material/pipeline bins. Use
   packed uint32 indices with `firstIndex`/`vertexOffset`; `firstInstance`
   indexes a 16-byte draw record mapping to the frame instance and stable
   cluster/triangle identity (no native draw-ID assumption). Keep unused argument tails zero and split
   native calls by device draw limits. CPU records bins, not selected clusters;
   a command-count extension and bindless material resolver are unnecessary.
7. Check every append against the admission-proven bounds. Finalize after all
   selection work: if an instance reports overflow/invalid metadata, zero its
   cluster commands and enable prebuilt full-source section rescue commands in
   the same frame. Reserve slots for rescue commands independently. Test forced
   tiny capacities; simply clamping and showing a partial cut is forbidden.
8. Compare sorted GPU cluster/instance identity sets against CPU flat and BVH
   oracles using bounded diagnostic readback tagged by revision/frame. Near a
   documented FP threshold tie, verify a complete valid alternative cut and
   recheck with a threshold offset; do not ignore arbitrary set differences.

## TODO and acceptance

- [x] Implement instance/product shader ABI and stable material bins.
- [x] Implement graph scratch/reset/seed/setup/breadth-first selection passes.
- [x] Implement exact paired predicate and conservative frustum filtering.
- [x] Implement indirect command packing, zero tails and per-bin raster recording.
- [x] Implement same-frame whole-instance rescue and stale-frame protection.
- [x] Match Animals full/1 px/4 px GPU identities to both CPU oracles; exercise
  threshold equality/offset, near plane, empty view and queue/command saturation.
- [x] Capture matched Animals rendered/triangle/cluster views and measure
  optimized costs, including a conventional whole-mesh LOD comparison.
- [ ] Add synthetic GPU oracle comparisons for seams, terminal forests, ties,
  near-plane cases, empty views, threshold sweeps and forced saturation.
- [ ] Capture Debug Vulkan textured dense/analytic fixtures with zero validation
  errors and source/CPU/GPU visualizations; retain conventional OpenGL output.
- [x] Inspect command traces/metrics to establish no normal-frame selection
  readback, CPU cut, or CPU loop over selected clusters.

Validation: affected Graphics/graph/Render tests plus real Debug Vulkan MCP
runtime. Measure preliminary RelWithDebInfo selection and zero-tail costs after
correctness; CG6 owns performance acceptance. Same triangle counts alone do not
establish oracle equivalence or coverage.

Implementation: `ClusterGpuSelection` is composed in `RenderResourceResolver`.
`cluster_gpu_pipeline` extends the existing compiled graph with 32 alternating
setup/traversal levels and finalization before G-buffer indirect reads. Native
work is recorded through CG2's checked interfaces. The compute ABI uses ten
storage bindings, including read-only control storage; the PBR raster variants
reuse instance/draw bindings 10/11. Unsupported materials remain conventional.
See [execution evidence](../../../../.spec/journal/2026-12-06-render-cg4.md) for
observed results and outstanding acceptance.

The user scoped native work to Animals. Extra synthetic/textured/OpenGL cases
above remain broader acceptance work; no new result is claimed for them.
The [traditional LOD comparison](../../../../.spec/journal/2026-12-06-animals-traditional-lod.md)
records matched render quality, PSNR/SSIM and measured performance limitations.
