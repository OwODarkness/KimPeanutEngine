# CG0 — Baseline, Fixtures, and Admission Contract

- Status: complete at the user-accepted baseline scope (2026-12-06); no further CG0 testing requested.
- Dependencies: none. Exit status: [roadmap](../TODO.md).
- Architecture: [PLANS](../PLANS.md); evidence: [journal](../../../../.spec/journal/2026-12-06-render-cg0.md).

## Concrete outcome

Freeze the workload, product/instance ABI, eligibility rules, and acceptance
numbers before choosing optimizations. This stage does not start a broad mesh
or material refactor. Pin the studied dependency/license/build boundary from
[references](../references.md) before adding a dependency.

Version-1 decisions are frozen in the [CG0 implementation contract](CG0-contract.md).
The [fixture suite](../../../../tools/validation/cluster_geometry/cg0_fixtures.json),
[topology oracle](../../../../tools/validation/cluster_geometry/cg0_topology.json),
[hardware/effective-RHI distinction](../../../../tools/validation/cluster_geometry/cg0_hardware.json)
and [runner workflow](../../../../tools/validation/cluster_geometry/README.md)
are concrete CG0 deliverables. Execution evidence is collected in the
[CG0 journal](../../../../.spec/journal/2026-12-06-render-cg0.md).

## Plan

1. Recheck the current branch and affected owners: decoder/Resource processors,
   preparation/catalog, resolver, scene packets, material shader variants,
   checked graph recorder, storage bindings, buffer capabilities, and stats.
   Record reuse/placement decisions and relevant unresolved RG prerequisites.
2. Specify supported source domains: triangle-list, opaque static geometry,
   existing vertex layout, positive uniform rigid transforms, perspective and
   orthographic views, explicitly compatible shaders. Unsupported content keeps
   the conventional path with a reason code.
3. Freeze product record widths, cache identity, terminal/original sentinels,
   instance table ABI, bin key, maximum view/queue depths, checked allocation
   arithmetic, and whole-instance admission/rescue policy. Record actual device
   compute, multi-draw, and indirect-first-instance limits from neutral capabilities.
4. Build deterministic small fixtures: adjacent groups with changing borders;
   UV/normal/material seams; disconnected/open/thin surfaces; stalled
   simplification; near-plane/inside-sphere views; mixed admitted/fallback
   sections. Include source topology/triangle identity for structural checks.
5. Use the imported [Threedscans Animals fixture](../../../../asset/level/threedscans_animals.level)
   as the first dense baseline: four animal geometries plus shared ground,
   7,877,084 unique / 8,267,234 instantiated triangles. The [manifest](../../../../tools/validation/cluster_geometry/animals_fixture.json)
   records exact source/model hashes and current overview camera. Add an isolated
   dense-mesh view and a many-instance variant, then freeze camera paths and
   1920x1080 viewport. Retain Sponza for shading/material regression only; it
   cannot satisfy geometry-scaling acceptance. Repeated instances do not prove
   unique-geometry LOD scaling. Check source redistribution terms before
   publishing third-party model bytes.
6. Capture the conventional path with existing instancing enabled, then freeze
   the proposed targets below or document a source-backed revision before work.

## Frozen budgets

The original proposed values below are retained by contract v1. They are future
CG4-CG6 acceptance targets; conventional CG0 measurements are not achievement
claims. The contract additionally freezes image/depth/normal tolerances and
the Editor-owned V diagnostic boundary.

- Default error 1 px; sweep 0.5/1/2/4 px. This is an estimator setting, not an
  exact final-image bound.
- Dense far view: at least 75% fewer submitted triangles than source full detail.
- Selection/setup GPU p95 <= 1.0 ms at 1080p on the recorded development GPU.
- Many-instance fixture: at least 20% lower Render preparation+record CPU median
  than conventional instancing, with total graph GPU p95 no worse than +5%.
- Dense geometry fixture: at least 10% lower total graph GPU median at the
  accepted quality setting. Equal-cut CPU/GPU comparison isolates submission.
- Small/Sponza conventional fallback: CPU median increase <= max(0.05 ms, 5%);
  GPU p95 increase <= max(0.10 ms, 5%). Disabled mode is image-identical under
  frozen jitter/history settings.
- Initial per-view selection scratch/argument budget 64 MiB, resident cluster
  payload budget 512 MiB, maximum accepted search depth 32. Report conventional
  geometry retained for RT/shadows separately and include it in total memory.
  These are policy caps, not allocation requirements; over-budget data falls back.

Freeze full-detail parity and simplified silhouette/depth/normal/color tolerances
per fixture using reference captures in this stage. Zero introduced cracks,
duplicate replacement coverage, invalid accesses, and validation errors are
hard gates. Performance targets are proposed until baseline evidence is attached;
do not rewrite them retroactively to mark a failing implementation accepted.

## TODO and validation

- [x] Import and visibly render the full-detail Animals level with source-count
  manifest and matte inspection material. [Evidence](../../../../.spec/journal/2026-12-06-threedscans-animals-import.md).
- [x] Record baseline revision, owner search, and capability/format constraints.
- [x] Verify dependency license and pin build/header revision policy.
- [x] Freeze product/instance/bin/admission ABI and numeric limits.
- [x] Add fixture manifests, topology oracle, camera paths, and image tolerances.
- [x] Record Debug Vulkan baseline and OpenGL conventional captures through MCP.
- [x] Record rebuilt RelWithDebInfo paired baseline and freeze budgets.

Exit: reproducible manifests and evidence exist; no cooker or GPU capability is
claimed by this stage. Map fixture/tool changes to targeted tests; runtime
evidence follows [usage](../usage.md).

The collected baseline is accepted for starting CG1 planning/implementation.
This closes the prerequisite stage, not cluster-renderer performance or lifecycle
acceptance. The early triangle diagnostic and separate Debug presentation abort
follow-up are recorded in the journal; full runtime recovery remains unverified.
