# Cluster Geometry Roadmap

**Status: CG0-CG3 complete; CG4 implemented and Animals baseline verified,
2026-12-06. CG5 integration and CG6 broader acceptance remain pending.**
Architecture: [PLANS](PLANS.md); entry: [overview](overview.md);
contract: [spec](../../../.spec/specs/render-cluster-geometry.md).

Stage plans own their concrete execution TODOs. This page owns stage exit
acceptance; check an item only after its evidence is linked.

The first [dense baseline scene](../../../asset/level/threedscans_animals.level)
is imported and visible (8,267,234 instantiated triangles). [Manifest](../../../tools/validation/cluster_geometry/animals_fixture.json)
and [import evidence](../../../.spec/journal/2026-12-06-threedscans-animals-import.md)
record it. CG0 now includes isolated/many-instance views, topology cases,
camera paths, 1080p baselines and a frozen implementation contract. The user
accepted this baseline and requested no further CG0 testing. [Execution evidence](../../../.spec/journal/2026-12-06-render-cg0.md)
records timing conditions and the separate open Debug presentation follow-up.
Sponza remains a renderer regression fixture, not the primary geometry benchmark.

## Core program

- [x] **[CG0](.plan/CG0.md):** freeze source-backed ABI/admission decisions,
  deterministic fixtures, baseline measurements, and numeric budgets before
  performance-driven implementation.
- [x] **[CG1](.plan/CG1.md):** deterministic offline cooking produces a validated,
  compatible cluster-group DAG plus search BVH, with seam/stall/invalid-input
  coverage and a revisioned product cache. [Evidence](../../../.spec/journal/2026-12-06-render-cg1.md).
- [x] **[CG2](.plan/CG2.md):** checked compute/indirect RHI and graph contracts
  execute a bounded GPU-producer/indirect-consumer fixture on Debug Vulkan;
  unsupported OpenGL commands preserve conventional rendering. [Evidence](../../../.spec/journal/2026-12-06-render-cg2.md).
- [x] **[CG3](.plan/CG3.md):** prepared-product residency, admission, retirement,
  and a CPU cut oracle preserve source coverage and render full-detail parity.
  Real cluster-ID colors join the editor V cycle. [Evidence](../../../.spec/journal/2026-12-06-render-cg3.md).
- [x] **[CG4](.plan/CG4.md), Animals baseline:** GPU search/cut equals the oracle away from documented
  numeric ties, produces complete bounded indirect bins, and requires no CPU
  cut/readback for normal-frame submission.
  [Evidence](../../../.spec/journal/2026-12-06-render-cg4.md).
  Additional native/synthetic fixture coverage remains listed in the stage plan.
- [ ] **[CG5](.plan/CG5.md):** supported materials, motion, picking, rigid updates,
  mixed fallback, shadows, and RT remain correct under the documented scope.
- [ ] **[CG6](.plan/CG6.md):** textured Sponza, dense geometry, lifecycle/failure,
  Vulkan validation, OpenGL fallback, and optimized matched budgets pass.

Core completion requires every CG0-CG6 exit. No performance win, watertightness
guarantee on arbitrary input, or runtime compatibility is claimed yet.

## Separate extensions

- [ ] **[CG7](.plan/CG7.md), deferred until CG6:** prove full-coverage conservative
  Hi-Z and same-frame rejected-work recovery before accepting occlusion savings.
- [ ] **Streaming decision, no implementation plan yet:** only after resident
  workload measurements demonstrate a memory/residency requirement; preserve a
  complete resident fallback and introduce page dependencies in a separate spec.
- [ ] **Specialized rasterization decision:** visibility buffers, software
  rasterization, mesh shaders, compression, and indirect-count submission each
  need a measured bottleneck and their own contract.

## Decisions to close in CG0

- [x] Verify pinned meshoptimizer license/build integration and demo-header
  maintenance boundary; no vendored modifications or accidental NV-only dependency.
- [x] Freeze initial geometry/memory limits, shader ABI, and exact supported
  transform/material set; proposed defaults live in the stage plans.
- [x] Record which relevant RG1 checked-command/resource contracts need extension;
  existing RG/GI acceptance gaps remain independently tracked.

Evidence: [planning journal](../../../.spec/journal/2026-12-06-render-cluster-geometry.md).
Parent: [Render roadmap](../TODO.md).
