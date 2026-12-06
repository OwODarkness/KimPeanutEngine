# Cluster Geometry Reference Study

Study date: **2026-12-06**. Question: how to cook compatible static-mesh cluster
LODs, select one surface representation on the GPU, and feed KimPeanutEngine's
existing G-buffer without adopting a full virtualized renderer.

The revisions below were obtained from GitHub file-resource responses and source
was inspected through the GitHub connector. These are source studies, not local
builds or performance validation of the reference repositories.

## meshoptimizer: generation and exact cut convention

Repository: `zeux/meshoptimizer`, inspected `master` at
`a225a5772c29aef9fc8c182791dcaba048817cf9`.

| Source | Observed behavior |
| --- | --- |
| [`demo/clusterlod.h`](https://github.com/zeux/meshoptimizer/blob/a225a5772c29aef9fc8c182791dcaba048817cf9/demo/clusterlod.h) | `clodBuild` partitions clusters, locks group boundaries, simplifies, and reclusters. `clodCluster::refined` records the finer generating group. `clodGroup::simplified` defines transition bounds/error. `clodBuildHierarchy` constructs a per-level spatial BVH forest. |
| [`demo/nanite.cpp`](https://github.com/zeux/meshoptimizer/blob/a225a5772c29aef9fc8c182791dcaba048817cf9/demo/nanite.cpp) | `boundsError`, `countTriangles`, and viewpoint cut extraction demonstrate the paired group/generating-group threshold tests; the sample is a CPU extraction/counting reference, not proof of our GPU implementation. |
| [`src/meshoptimizer.h`](https://github.com/zeux/meshoptimizer/blob/a225a5772c29aef9fc8c182791dcaba048817cf9/src/meshoptimizer.h) | Meshlet builders, attribute-aware simplification, and `meshopt_partitionClusters` provide lower-level operations behind the demo adapter. |

The header explicitly distinguishes tight per-cluster bounds from monotonic
LOD metrics. Its build loop merges earlier bounds, propagates accumulated error,
and emits terminal groups when simplification stalls. It does not require every
mesh to collapse into one root. Partition size is a target, not a hard maximum.
Border-dilation options can mutate input positions; they must be disabled for
the first shared-source-vertex product.

**Adopt:** cluster-group DAG, regrouping, transition-bound/error separation,
paired cut predicates, terminal groups, and CPU/BVH comparison oracle.
**Adapt:** isolate a pinned upstream adapter in Resource; serialize our own CPU
records, preserve material sections and shader attributes, and validate exact
product revisions. Use conventional uint32 index ranges rather than require a
meshlet-local-index GPU format.
**Reject for core:** treating the demo header as an unversioned stable engine
API, default sloppy/dilation policies without fixture evidence, and importing
third-party types into Render contracts. The repository license and dependency
build arrangement must be verified during CG0/CG1 before integration; this study
does not claim that integration has already been approved or implemented.

## NVIDIA vk_lod_clusters: GPU search and rendering separation

Repository: `nvpro-samples/vk_lod_clusters`, pinned at
`5da505b45074243de8656f8f05ae63b64cec2211` (the same inspected revision used in the
preceding feasibility discussion).

| Source | Observed behavior |
| --- | --- |
| [`src/scene_cluster_lod.cpp`](https://github.com/nvpro-samples/vk_lod_clusters/blob/5da505b45074243de8656f8f05ae63b64cec2211/src/scene_cluster_lod.cpp) | `Scene::buildGeometryLod` configures a modified meshoptimizer adapter; `storeGroup` records generating-group links and attributes; `buildGeometryLodHierarchy` builds spatial nodes and merged metrics. |
| [`shaders/traversal_run.comp.glsl`](https://github.com/nvpro-samples/vk_lod_clusters/blob/5da505b45074243de8656f8f05ae63b64cec2211/shaders/traversal_run.comp.glsl) | Traverses search nodes/groups, applies LOD/visibility policy, and enqueues group work; streaming logic is optional through compile-time/configuration paths. |
| [`shaders/traversal_run_groups.comp.glsl`](https://github.com/nvpro-samples/vk_lod_clusters/blob/5da505b45074243de8656f8f05ae63b64cec2211/shaders/traversal_run_groups.comp.glsl) | Checks each cluster's generating-group metric in the opposite direction before appending renderable clusters; a group traversal alone is insufficient. |
| [`src/renderer_raster_clusters_lod.cpp`](https://github.com/nvpro-samples/vk_lod_clusters/blob/5da505b45074243de8656f8f05ae63b64cec2211/src/renderer_raster_clusters_lod.cpp) | Organizes resident traversal buffers, updates the pixel-error threshold, and submits indirect mesh tasks for rasterization. |
| [`docs/lod_generation.md`](https://github.com/nvpro-samples/vk_lod_clusters/blob/5da505b45074243de8656f8f05ae63b64cec2211/docs/lod_generation.md) | Explains locked/reassigned boundaries, the DAG versus search tree, and expanding transition spheres to prevent perspective-induced metric reversal. |
| [`README.md`](https://github.com/nvpro-samples/vk_lod_clusters/blob/5da505b45074243de8656f8f05ae63b64cec2211/README.md) | Separates preloaded/streaming scene paths; describes conventional raster, RT, and hybrid consumers with different visibility requirements. |

**Adopt:** shared cooked geometry with separate search, selection, and raster
consumers; fully resident mode before streaming; GPU-produced render lists;
separate primary-view culling from RT geometry demand.
**Adapt:** use our neutral checked RHI and render graph, bounded multi-dispatch
search, conventional indexed multi-draw bins, and existing material bindings.
**Reject for core:** NV cluster acceleration structures, device-address-heavy
shared structs, mesh-shader dependency, persistent traversal kernel assumptions,
visibility-buffer shading, streaming/CLAS allocation machinery, and copying the
sample's modified adapter. Those choices solve a broader hardware-specific task.

## Mapping back to KimPeanutEngine

[Dependencies](dependencies.md) names the existing owners inspected. The cooker
belongs in Resource; prepared publication belongs in Runtime composition; cut
selection and material/instance bins belong in Render; physical allocations,
dispatch/draw translation, and completion-safe destruction belong in Graphics.
No source is copied by this planning task. Reproduce invariants and experiments,
not another engine's ownership graph or performance claims.

Related local studies: [gkNextEngine](../../graphics/gknext_reference.md),
[engine-reference index](../../engine-reference/README.md).

## CG1 integration

The pinned upstream source is acquired through `cmake/Meshoptimizer.cmake` with
an archive SHA-256, static builds only and demo/gltfpack/install disabled. The
private Resource adapter uses regular attribute-aware simplification, explicit
vertex locks and callback copies. Open and nonmanifold edges plus coincident
seams remain protected; source raster-degenerate triangles remain in full-detail
coverage. Its dependency fingerprint includes `kp-strict-adapter-v3`. A
Resource-owned spatial binary forest replaces the demo's public node types.
The tool carries the upstream MIT notice under its `licenses/` directory.

## CG2 compute/indirect adaptation

The pinned NVIDIA raster renderer was inspected again for its setup -> indirect
dispatch -> finalization -> raster barriers. KimPeanutEngine uses those phases
through existing neutral graph declarations and checked recording, with storage
and indirect usage declared at allocation. The Vulkan implementation stays on
the graphics queue, enables queried indirect features, and uses conventional
indexed arguments rather than mesh-task commands or device-address records.
The [CG2 journal](../../../.spec/journal/2026-12-06-render-cg2.md) records its
native bounded fixture; it is not evidence of GPU valid-cut selection.


## CG3 resident reference

Re-read pinned meshoptimizer `demo/nanite.cpp` `boundsError` / `countTriangles`
and `demo/clusterlod.h`: map paired generating/refined group predicates to the
pure Resource oracle. Flat iteration and BVH search remain independently
structured; ancestry coverage and oriented component-aware boundary checks
supply additional proof. Adopt no native submission or camera ownership.
See [CG3 journal](../../../.spec/journal/2026-12-06-render-cg3.md).

## CG4 bounded GPU traversal

Inspected NVIDIA `vk_lod_clusters` at
[`5da505b45074243de8656f8f05ae63b64cec2211`](https://github.com/nvpro-samples/vk_lod_clusters/blob/5da505b45074243de8656f8f05ae63b64cec2211/shaders/traversal_run_groups.comp.glsl).
Its group loop evaluates the generating-group predicate in the opposite
direction before binning. Retain that cut invariant, then perform visibility
filtering. Adapt to 32 bounded breadth-first dispatch levels, neutral indexed
commands, and the existing checked frame graph. Do not adopt persistent queues,
GPU addresses, mesh shaders, streaming, or NV cluster-AS requirements. Exact
optimized shader descriptor contracts are checked against CG2 reflection.
See [CG4 journal](../../../.spec/journal/2026-12-06-render-cg4.md).
