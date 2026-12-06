# Cluster Geometry Dependencies and Reuse

**Status: CG0-CG4 owner map implemented; CG4 native acceptance in progress.** [Architecture](PLANS.md) defines the data contract.

| Operation | Existing candidate inspected | Reuse/extension decision |
| --- | --- | --- |
| Mesh decoding and source sections | `engine/runtime/asset/mesh.h`, `engine/runtime/core/data/mesh.h` | Consume existing `MeshData`; Asset keeps identity/import diagnostics; no Render loader |
| Offline derived CPU artifacts | `engine/runtime/core/resource/resource_pipeline.h` | Add a focused cluster cooker/adapter beside existing processors; keep meshoptimizer private |
| Prepared publication | `engine/runtime/render_asset_preparer.h`, `engine/runtime/render/prepared_render_asset_catalog.h` | Extend preparation/catalog with immutable derived product records; no per-frame processing |
| GPU resource resolution | `engine/runtime/render/render_resource_resolver.h` | Compose focused resident cluster resources under existing resolver lifecycle; retain one owner of handles |
| Scene candidates and materials | `engine/runtime/render/render_world/scene_visibility.cpp`, `scene_draw_list_builder.cpp`, `engine/runtime/render/passes/scene_draw_recorder.h` | Reuse section eligibility/material resolution and frame snapshots; keep existing scalar/instanced fallback |
| Frame upload and motion | `engine/runtime/render/frame_context.h`, `submitted_transform_history.h` | Reuse safe frame slots and previous-submitted transform semantics; add explicit cluster instance ABI |
| Selection algorithm and scratch | Existing pass ownership pattern under `engine/runtime/render/passes/` | Add a focused cluster selection pass with its scratch/layout/revision state; do not grow orchestration into the algorithm owner |
| Commands and buffers | `engine/runtime/graphics/backend/common/command_recorder.h`, `buffer_types.h`, `resource_binding.h`, `pipeline_types.h` | Extend shared validation and backend translation for the actual compute/indirect consumer |
| Scheduling and checked access | `engine/runtime/render/render_graph/` | Extend graph usages/native contracts/checked recorder, retain one schedule and physical buffer mapping |
| Hi-Z | `engine/runtime/render/gi/hierarchical_depth.h`, `engine/runtime/render/passes/hierarchical_depth_pass.h` | CG7 may reuse extent/reduction ownership; valid-only min/max is insufficient for full occluder coverage |
| RT and shadow geometry | `engine/runtime/render/ray_tracing/ray_tracing_scene.h`, `engine/runtime/render/passes/shadow_pass.cpp` | Keep full conventional geometry initially; never derive secondary visibility from camera cut |
| Metrics/control | Existing Render stats, commands, settings, and graph metrics | Extend owned schemas rather than create a new transport, profiler, or UI framework |

The source paths above are repository-relative; proposed class/file names in
stage plans are destinations to confirm with placement evidence, not existing APIs.

## Direction and lifetime

```text
Asset -> CPU source data
Resource -> derived CPU product (private meshoptimizer dependency)
Runtime composition -> prepared immutable catalog
Render -> product/instance/material policy -> neutral RHI requests
Graphics -> native allocations, command encoding, completion-safe destruction
```

Resource does not depend on Render or Graphics. GPU-native handles/types do not
enter Asset, Resource products, Gameplay, or the serialized format. Gameplay
continues publishing mesh/material source identities through its existing sink.
No new concrete Runtime -> Editor target edge is allowed.

Reference repositories are design evidence. The initial external algorithm
candidate is upstream meshoptimizer, pinned and licensed through normal build
integration; NVIDIA's sample and modified adapter are not imported wholesale.
Do not edit `third_party/`. A new dependency or CMake edge must be recorded in
CG1 implementation evidence; none is added by planning.

## Placement record

Operation: prepare compatible CPU geometry and consume it through one Render
selection owner. Existing owners above cover loading, publication, resources,
materials, and synchronization. Keep the cooker adapter local to Resource
because only cooking needs its API. Keep GPU traversal state with its pass
because dispatch layout and lifetime are cohesive. Do not place either algorithm
in `DeferredRenderer`, `RenderSystem`, a generic utility bucket, or a shared
mutable context. [Lifecycle](lifecycle.md) defines publication and retirement.


CG3 separates `ClusterGeometryProduct` (format, validation and CPU oracle) from
`ClusterGeometry` (offline cooker with private meshoptimizer). AssetRuntime,
Runtime preparation and Render link the product library, not the simplifier.
The new Asset cache reader and composed Render resident owner extend the
existing transaction, resolver, material pipeline and scene recorder; neither
frame orchestration nor Resource acquires native GPU ownership.

CG4 composes `ClusterGpuSelection` beside residency in the same resolver.
`cluster_gpu_pipeline` owns its immutable stage layouts and graph adapter;
selection queues, instance/control tables, bins, delayed comparison and retirement
stay with the selector. `DeferredRenderer` forwards the frame inputs and imports
owned resources. `SceneDrawRecorder` reuses section packets/material bindings and
records bounded indirect calls per bin. `FrameContext` retains binding caches;
storage generation/range participates in GPU material binding keys. Frustum plane
export and temporal identity packing extend their existing domain owners.
No new runtime module, third-party dependency or native backend access is added.
The GPU shader contract test explicitly links the existing `KP::Shaderc` target.
