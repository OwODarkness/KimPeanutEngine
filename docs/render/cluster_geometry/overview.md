# Lightweight Cluster Geometry Overview

**Status: CG4 implemented; Animals baseline verified, 2026-12-06. Offline
hierarchy/cache, residency, GPU valid-cut selection and indexed indirect bins
work alongside independent CPU diagnostics. Editor V cycles Lit/Triangles/Clusters.
CG5 integration and CG6 broader acceptance remain open.**

[CG4 evidence](../../../.spec/journal/2026-12-06-render-cg4.md) records native
oracle/failure checks and the CPU/load fixes. The
[Animals comparison](../../../.spec/journal/2026-12-06-animals-traditional-lod.md)
includes full mesh, conventional mesh LOD and Lightweight Nanite, with rendered
and triangle views, PSNR/SSIM and optimized timing. Lower GPU timed-pass cost
does not yet improve actual frame throughput; CPU recording costs more.

Build a compatible cluster hierarchy offline, select a valid cut on the GPU,
and efficiently rasterize the selected visible clusters. This is a bounded
Nanite-inspired static-geometry system, not a promise of Nanite feature parity.

The first version keeps all admitted geometry resident and uses conventional
indexed hardware rasterization into the existing G-buffer. It supports an
explicit opaque-material ABI and retains the conventional mesh path for
unsupported content and backends. Streaming, software rasterization, visibility
buffers, mesh shaders, deformation, and dynamic RT cluster builds are outside
core acceptance.

```text
Asset source mesh
  -> Resource offline cooker: compatible cluster-group DAG + search BVH
  -> Runtime prepared catalog: immutable, validated CPU product
  -> Render: resident handles + instance/material bins
  -> GPU: hierarchy search -> valid cut -> frustum filter -> indirect arguments
  -> Graphics/RHI: indexed hardware rasterization -> existing G-buffer/shading
```

The LOD DAG describes replacement relationships. The BVH accelerates searching
those relationships. They are different structures. A hierarchy of independently
simplified meshlets does not establish compatible boundaries or a valid cut.

## Available baseline scene

[Threedscans Animals](../../../asset/level/threedscans_animals.level) is imported
and rendered through the conventional path. It contains four dense animal meshes
and one shared ground mesh: 7,877,084 unique triangles and 8,267,234 triangles
with the source's ground instances. The level preserves the source layout and
adds a matte material, lighting and an overview camera. It is the first dense
geometry fixture; Sponza remains a shading/material regression fixture.

[Fixture manifest](../../../tools/validation/cluster_geometry/animals_fixture.json)
records source hashes, model hash, counts, bounds and launch arguments. Imported
source/product bytes stay local; reproduce the archive import before using the
level in a fresh checkout. [Import evidence](../../../.spec/journal/2026-12-06-threedscans-animals-import.md).
CG0 baseline collection and the frozen contract are now complete at the scope
accepted by the user. See [CG0 evidence](../../../.spec/journal/2026-12-06-render-cg0.md)
for measurement conditions and the open Debug presentation recovery follow-up.

## Documents

| Question | Authority |
| --- | --- |
| Architecture, product, cut rule, and stage map | [PLANS](PLANS.md) |
| Current stage status and acceptance | [TODO](TODO.md) |
| Startup, frame lifetime, failure, and shutdown | [Lifecycle](lifecycle.md) |
| Existing owners and allowed dependencies | [Dependencies](dependencies.md) |
| Limits and unresolved engineering risks | [Risks](risks.md) |
| Planned controls, evidence, and validation workflow | [Usage](usage.md) |
| Pinned source studies and adaptation decisions | [References](references.md) |
| Local agent contract | [AGENTS](AGENTS.md) |
| Cross-stage implementation contract | [Spec](../../../.spec/specs/render-cluster-geometry.md) |
| Planning evidence | [Journal](../../../.spec/journal/2026-12-06-render-cluster-geometry.md) |

## Subtasks

Each stage has a concrete design and its own execution TODO in the linked plan.

| Stage | Deliverable | Dependencies |
| --- | --- | --- |
| [CG0](.plan/CG0.md) | Fixtures, admission, baseline, and frozen budgets | None |
| [CG1](.plan/CG1.md) | Offline compatible hierarchy and versioned CPU product | CG0 |
| [CG2](.plan/CG2.md) | Compute/indirect RHI and graph hazards | CG0 |
| [CG3](.plan/CG3.md) | Resident integration and CPU cut oracle | CG1 |
| [CG4](.plan/CG4.md) | GPU hierarchy search, cut, and indirect rasterization | CG2, CG3 |
| [CG5](.plan/CG5.md) | Materials, motion, picking, shadow/RT fallback | CG4 |
| [CG6](.plan/CG6.md) | Integrated correctness, lifetime, and performance acceptance | CG0-CG5 |
| [CG7](.plan/CG7.md) | Optional conservative Hi-Z occlusion | Accepted CG6 |

CG0-CG6 define the core outcome. CG7 is a separate extension; streaming and
specialized rasterization require later plans. Existing RG/GI acceptance stays
independent. Only the graph/RHI prerequisites actually consumed here gate this
program; unrelated graph feature completion is not required.

Parent: [Render overview](../overview.md).
