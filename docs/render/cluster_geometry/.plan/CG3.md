# CG3 — Resident Products and CPU Cut Oracle

- Status: proposed. Dependencies: [CG1](CG1.md).
- Owners: Runtime prepared publication, Render residency/selection reference,
  Graphics allocation and safe destruction.
- Exit status: [roadmap](../TODO.md).

## Concrete outcome

Render cooked geometry through existing indexed commands and prove the cut on
the CPU before porting it to GPU. The oracle is diagnostic/test infrastructure,
not the production per-frame selection implementation.

## Plan

1. Extend `RenderAssetPreparer` and `PreparedRenderAssetCatalog` with ready,
   immutable product records keyed by source/cooker/layout revision. Treat
   cluster products as optional for ordinary scenes, required in strict cluster
   fixtures. Preserve conventional source meshes/materials and failure reasons.
2. Extend `RenderResourceResolver` by composition with a focused resident owner.
   Upload shared source vertices, all LOD index ranges, DAG/BVH metadata, and
   original-section rescue index ranges into versioned arenas through Graphics.
   Keep immutable records separate from safe-slot selection scratch. Resource
   owns no GPU handles; Render owns one handle generation; Graphics owns storage.
3. Prove conservative all-node/all-cluster capacity bounds for admitted instances
   and reserve per-material-bin ranges. Include alignment, duplicated section
   data, original rescue ranges, frame slots, and old generations awaiting
   retirement in memory accounting. Reject whole instances before recording when
   budgets cannot fit. Missing products/variants retain conventional packets.
4. Implement a pure CPU flat evaluator of [the exact cut rule](../PLANS.md#valid-cut-rule)
   and an independently structured BVH evaluator. Compare cluster identity sets,
   not just triangle counts. Share the error convention and sentinel semantics
   but avoid comparing two calls to the same traversal as an oracle.
5. Sweep camera, threshold, scale, projection, near plane and exact-threshold
   cases. Check replacement ownership along generating-group relationships and
   compatible boundary edges on analytic seam fixtures. A simplified triangle
   does not have a one-to-one source-triangle label; triangle-count equality is
   not proof of a valid cut. Use source coverage only for the full-detail cut,
   and geometry/depth/boundary checks for simplified cuts.
6. Record CPU-selected clusters with existing direct `DrawIndexed` into the
   G-buffer using source materials. Disable frustum/occlusion for cut coverage
   proofs, then add conservative frustum tests separately. Compare full-detail
   source versus packed-cluster images; allow draw-order/FP tolerances only if
   frozen and justified in CG0. Do not demand source-image identity for simplified
   geometry or silently accept new cracks because average image error is small.
7. Test resident generation replacement, partial upload failure, source reload,
   scene removal, low-budget fallback, and orderly shutdown. Publish generations
   atomically and retire after completion; preserve the last good product.

## TODO and acceptance

- [ ] Extend prepared catalog/preparer with optional/strict product behavior.
- [ ] Add resident resources, source rescue ranges, byte accounting and bounds.
- [ ] Implement cached admission and generation-safe replacement/retirement.
- [ ] Implement independent flat/BVH cut evaluators and topology/boundary oracle.
- [ ] Add `ClusterCut`/`ClusterResidency` focused tests and fallback consumer tests.
- [ ] Capture Debug Vulkan full-detail and threshold-sweep fixtures through MCP.
- [ ] Record full-detail material parity, crack/coverage results, reload/failure
  lifetime evidence and OpenGL conventional fallback.

Validation: affected Resource/catalog, `RenderSystemTest`, Render draw/material
tests, and Graphics lifetime consumers as appropriate; preview selected CTest.
Runtime rendering requires Debug Vulkan MCP evidence including canonical textured
Sponza. The CPU oracle's performance is not core acceptance and does not satisfy
CG4's GPU requirement.
