# Cluster Geometry Agent Guide

Read the [repository contract](../../../AGENTS.md), [Render guide](../AGENTS.md),
[overview](overview.md), [architecture](PLANS.md), [roadmap](TODO.md), and the
specific stage plan before implementation. Source-backed decisions live in
[references](references.md); actual execution evidence belongs in the central
[journal](../../../.spec/journal/2026-12-06-render-cluster-geometry.md).

- CG0/CG1 establish the baseline and CPU product for a Render feature with RHI prerequisites,
  not a new top-level runtime module or a renderer replacement.
- Preserve the distinction between the replacement DAG, search BVH, cut
  selection, and visibility tests. Do not substitute per-mesh discrete LOD for
  CG4's within-mesh GPU cut acceptance.
- Resource owns offline CPU derivation; Asset owns identity and loading. Render
  consumes prepared products and never opens source or cooked files.
- Extend the prepared catalog, resource resolver, scene packet/material owners,
  checked graph recorder, and common RHI before adding parallel frameworks.
  A focused cluster pass owns selection scratch and algorithm state together.
- No native API types, meshoptimizer types, or implementation-header dependency
  may escape their selected implementation boundary. Do not modify vendored code.
- The core path uses fully resident geometry, conventional material bins, and
  indexed indirect draws. No mesh-shader, bindless, or indirect-count requirement
  may silently enter the base capability set.
- Never publish a partial cut on capacity failure. Admit whole instances against
  proven upper bounds and preserve exactly one geometry path per view/pass.
- Validate immutable products once per revision. Keep generation, capacity,
  readiness, and lifetime checks immediate; do not rebuild cuts on the CPU each
  normal frame or read back visible clusters to submit draws.
- Follow [usage](usage.md) for targeted validation. Runtime work needs Debug
  Vulkan MCP evidence; performance needs rebuilt RelWithDebInfo with matched
  modes. OpenGL must retain the conventional baseline.
- Each stage's `.plan/CGn.md` owns its execution TODO; `TODO.md` owns stage exit
  status. Record proposed versus observed budgets honestly. No unchecked gate
  becomes complete because a later stage starts.

Formal reviews, when requested or performed, belong in `.review/CGn.md` with the
exact stage ID. Do not create empty reviews or pre-write passing evidence.
