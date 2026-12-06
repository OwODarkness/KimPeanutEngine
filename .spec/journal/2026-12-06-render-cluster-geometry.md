# Lightweight Cluster Geometry Planning

- Status: complete for documentation planning; feature implementation not started.
- Date: 2026-12-06 (Asia/Shanghai).
- Spec: [render-cluster-geometry](../specs/render-cluster-geometry.md).
- Parent TODO: [cluster geometry](../../docs/render/cluster_geometry/TODO.md).
- Baseline: `6ed209429de50554ff810a8b3b2f83ca9221eb15`; existing unrelated
  Live2D configuration/source/test/docs edits and untracked journals preserved.

## What was done

Created an overview, architecture/ownership/lifecycle/reference/usage/risk pages,
module agent guide and roadmap, plus eight concrete stage designs with individual
execution TODOs. CG0-CG6 define resident geometry core acceptance; CG7 separately
defines optional conservative Hi-Z. Linked the program from Render overview,
plans, roadmap, project status and engine-reference index.

No runtime source, shader, CMake target, dependency, generated artifact or binary
was changed. The documents propose interfaces/limits and leave implementation,
numeric baseline freezing and runtime acceptance unchecked.

## Investigation and corrections

Inspected `SceneVisibility`, `SceneDrawListBuilder`, `SceneDrawRecorder`,
`RenderResourceResolver`, `RenderAssetPreparer`, `PreparedRenderAssetCatalog`,
Resource processors/mesh data, common buffer/pipeline/recorder/binding contracts,
hierarchical-depth policy and relevant target wiring. Storage bindings and
compute shader compilation support exist; general compute pipeline/dispatch and
indirect geometry submission still need a complete consumer-backed contract.

Pinned actual source studies:

- meshoptimizer `a225a5772c29aef9fc8c182791dcaba048817cf9`:
  `demo/clusterlod.h`, `demo/nanite.cpp`, `src/meshoptimizer.h`.
- NVIDIA vk_lod_clusters `5da505b45074243de8656f8f05ae63b64cec2211`:
  `src/scene_cluster_lod.cpp`, `shaders/traversal_run.comp.glsl`,
  `shaders/traversal_run_groups.comp.glsl`,
  `src/renderer_raster_clusters_lod.cpp`, `docs/lod_generation.md`.

The design uses a cluster-group replacement DAG and separate spatial search
forest. Cut acceptance includes both the containing-group and generating-group
tests; tight cluster bounds cannot replace monotonic transition bounds. Strict
cooking may emit multiple terminal groups. Original vertices and section borders
stay intact in the first version. NVIDIA's mesh-shader/CLAS/streaming assumptions
are not inherited by the proposed indexed-indirect consumer.

The GI min/max depth reduction skips invalid children. Its interval validity
does not prove full occluder coverage. CG7 therefore requires explicit coverage
semantics and same-frame rejected-work recovery before occlusion acceptance.

## Ownership/reuse record

Operation and acceptance: produce compatible offline CPU geometry, then select
and consume a valid GPU cut through existing shading and resource lifetimes.
Candidates and selected owners are recorded in the [dependency map](../../docs/render/cluster_geometry/dependencies.md).
Reuse Asset decoding, Resource processing, prepared catalog, resource resolver,
section/material packets, frame history and graph/RHI. A new cooker adapter stays
Resource-local because only it needs third-party APIs. A focused Render pass
keeps GPU traversal state with its algorithm. No generic utility/state bag or
new module dependency is introduced by documentation.

## Validation

- Required level: L0, documentation only.
- Before-edit placement: `./tools/agent/placement.ps1 -Paths docs/render/overview.md,docs/render/PLANS.md,docs/render/TODO.md,docs/status.md,docs/engine-reference/README.md -Pattern 'SceneVisibility|SceneDrawRecorder|StorageBufferBinding'` — PASS, zero scoped C++ files; symbol matches inspected. Structural result does not establish runtime placement correctness.
- Inline Python Markdown audit (`pathlib`, `re`, `unicodedata`, plus added parent
  lines from `git diff --unified=0`) — PASS: 24 documents, 124 relative links and
  anchors, all eight stage execution checklists, heading spacing and trailing
  whitespace. New/untracked Markdown was included explicitly.
- Final placement: `./tools/agent/placement.ps1 -Paths docs/render/cluster_geometry,docs/render/overview.md,docs/render/PLANS.md,docs/render/TODO.md,docs/status.md,docs/engine-reference/README.md,.spec/specs/render-cluster-geometry.md,.spec/journal/2026-12-06-render-cluster-geometry.md -Pattern 'SceneVisibility|SceneDrawRecorder|StorageBufferBinding'` — PASS; documentation scope has no C++ ownership edits.
- `git diff --check` and scoped `git -c core.safecrlf=false diff --check -- docs/render/overview.md docs/render/PLANS.md docs/render/TODO.md docs/status.md docs/engine-reference/README.md` — PASS. Git emitted line-ending conversion notices, not whitespace failures. Reviewed the five tracked parent diffs and all new design/stage pages for scope and proposed-versus-implemented claims.
- C++ build, CTest, runtime launches and performance samples: NOT RUN; no source
  or behavior changed, and these are future-stage evidence requirements.

## Remaining work and unverified areas

Every core implementation stage remains proposed. No hierarchy cooker, GPU
selection correctness, crack-free rendered output, resource-lifetime behavior,
performance saving or memory acceptance is claimed. Dependency license/build
integration and CG0 manifests/quality budgets remain implementation gates.
Reference source was read through GitHub; neither reference repository was built.
