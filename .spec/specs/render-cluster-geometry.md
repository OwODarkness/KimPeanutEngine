# Lightweight Cluster Geometry

- Status: CG4 implemented with Animals baseline verified (2026-12-06); CG5/CG6 remain open.
- Owner: Render, with Asset/Resource and Graphics-owned prerequisites.
- Parent TODO: [cluster geometry](../../docs/render/cluster_geometry/TODO.md).
- Architecture: [PLANS](../../docs/render/cluster_geometry/PLANS.md).
- Journal: [planning evidence](../journal/2026-12-06-render-cluster-geometry.md).

## Objective

Build a compatible cluster hierarchy offline, select a valid spatially varying
cut on the GPU, and efficiently render the selected visible clusters into the
existing G-buffer. Deliver staged plans and acceptance before implementation.

## Current state and scope

Existing CPU section visibility, conventional draws/instancing, prepared asset
catalog, storage bindings, graph metrics and Hi-Z are reusable. CG1 implements the
CPU product/cooker; CG2 adds checked compute/indirect RHI and graph hazards with
a native producer/raster fixture. CG3 adds immutable prepared residency,
independent CPU cut oracles and direct indexed diagnostic rendering; GPU cut
selection and bounded indirect bins now work in CG4's scoped Animals baseline. Source-backed
reference revisions and mappings live in [references](../../docs/render/cluster_geometry/references.md).

Core covers opaque static meshes, rigid positive-uniform transforms, explicit
material ABI, fully resident geometry, conventional indexed indirect raster,
and conventional fallback. Streaming, specialized rasterization, mesh shaders,
deformation and dynamic RT cluster acceleration are excluded. Optional Hi-Z
occlusion is CG7, outside the core exit.

## Invariants

- Asset owns source identity/loading; Resource owns derived CPU products;
  Runtime prepares immutable catalogs; Render owns cut/material/view policy;
  Graphics owns native resources, synchronization and completion-safe release.
- The replacement DAG and search BVH remain distinct; the cut covers admitted
  source surfaces without introduced cracks or duplicate replacement coverage.
- One path renders each domain; malformed, missing, unsupported or over-budget
  products preserve conventional geometry with observable reasons.
- Normal GPU-mode frames need no CPU cut/visibility readback or per-cluster CPU
  recording. Diagnostic readback never controls current-frame submission.
- Product validation is cached by exact revision; immediate readiness, range,
  capacity and lifetime checks remain. No per-frame source/cook scans.
- Same-frame rescue or frame rejection prevents a partial cut after GPU failure.
- RT/shadow geometry retains off-screen conventional surfaces. Existing graph,
  GI, material and editor acceptance is not implicitly closed by this program.

## Stages and acceptance

Canonical stage designs and per-stage execution TODOs are linked from the
[overview](../../docs/render/cluster_geometry/overview.md#subtasks).

- [x] CG0: frozen manifests, admission/ABI, baseline and budgets.
- [x] CG1: compatible deterministic CPU product and cache validation.
- [x] CG2: checked compute/indirect RHI and graph hazards with Vulkan evidence.
- [x] CG3: residency, CPU oracle and full-detail rendering/retirement proof.
- [x] CG4 Animals baseline: bounded GPU search/cut/indirect raster and forced-failure recovery; broader fixture coverage remains in the stage plan.
- [ ] CG5: admitted material/motion/picking/shadow/RT integration and fallback.
- [ ] CG6: complete correctness, quality, lifecycle, memory and performance gates.

CG7 is a separate extension. Stage exit status is authoritative in the module
TODO; this spec describes the overall outcome and does not duplicate execution
history. Numeric performance targets are proposed in CG0 and frozen with
baseline evidence before implementation; no results are claimed here.

## Validation plan

Planning is [Level 0](../../docs/validation_matrix.md): links, anchors, formatting,
placement/diff review. Future CPU, RHI and runtime stages use their focused
unit/consumer and Debug Vulkan MCP checks; public contracts require bounded
integration closure. Performance uses rebuilt RelWithDebInfo and paired windows.
Commands and capture rules live in [usage](../../docs/render/cluster_geometry/usage.md).

## Risks and open questions

See [risks](../../docs/render/cluster_geometry/risks.md). Important open work is
dependency/license integration, exact shader/material ABI, baseline/quality
threshold freezing, memory admission and zero-tail indirect cost, temporal and
RT surface mismatch, and occlusion coverage semantics. None blocks writing the
design; each gates its corresponding implementation acceptance.
