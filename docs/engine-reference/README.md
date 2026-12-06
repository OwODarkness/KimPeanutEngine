# Engine Reference Index

This directory contains durable design knowledge extracted from open-source engine studies. The documents describe transferable patterns and trade-offs for KimPeanutEngine; they are not source-import instructions.

## Reference matrix

| Design question | Reference engine | Repository / branch | KimPeanutEngine mapping |
|---|---|---|---|
| RHI backend abstraction and render graph | Sakura Engine | `SakuraEngine/SakuraEngine`, `engine` | `engine/runtime/graphics`, `engine/runtime/render` |
| ECS, reflection, and core containers | Sakura Engine | `SakuraEngine/SakuraEngine`, `engine` | runtime core and future world model |
| Editor and tool UI | Sakura Engine | `SakuraEngine/SakuraEngine`, `engine` | `engine/editor` |
| Asset → resource → RHI pipeline | Piccolo | `BoomingTech/Piccolo`, `main` | `engine/runtime/asset`, `core/resource`, `render` |
| Cross-API backend contracts | bgfx | `bkaradzic/bgfx`, `master` | `engine/runtime/graphics/backend/common` |
| Production rendering and shader/resource systems | Godot | `godotengine/godot`, `master` | graphics, resource, and editor boundaries |
| Render-system and shader-manager abstractions | Ogre | `Ogre3D/ogre`, `master` | render/resource ownership |
| Compact graphics and resource cache | Urho3D | `urho3d/urho3d`, `master` | asset and graphics scope control |
| ECS and scene as an alternative paradigm | Bevy | `bevyengine/bevy`, `main` | future gameplay/world architecture |
| Vulkan-first runtime rendering and validation | gkNextEngine | `gameknife/gkNextEngine`, `main` | modern renderer direction and validation workflow |

## Reference conclusions

- [Lightweight cluster geometry](../render/cluster_geometry/references.md) —
  pinned meshoptimizer cluster-group cooking/cut/BVH source and NVIDIA
  vk_lod_clusters traversal/raster source, adapted to Resource-owned CPU products,
  Render-owned GPU selection, conventional material bins and neutral indexed
  indirect RHI. [CG0-CG7 plans](../render/cluster_geometry/overview.md#subtasks)
  keep resident core acceptance separate from occlusion and future streaming.

- [C9 macro-declared commands](../command/.plan/C9.md#references-and-rejected-approaches)
  — public Unreal Header Tool design and LLVM option records, mapped to a
  restricted offline parser, generated Runtime descriptors and agent/MCP JSON.

- [Render graph completion references](../render/render_graph/references.md) —
  pinned Falcor external pass composition and Filament froxel/light assignment
  headers, mapped to typed external declarations, native pass contracts,
  Render-owned light policy and Graphics-owned GPU lifetime.

- [Central settings architecture](../settings/PLANS.md#references-and-decisions)
  — Unreal DeveloperSettings/section-registration documentation and Godot's
  `ProjectSettings` header, mapped to domain-owned schemas, restart metadata,
  typed active state and the existing Runtime/Editor thread boundary.
- [Selective editor UI bloom](../editor/.plan/ED5.md#reference-study-and-adoption)
  — public ImGui draw-command extension points and bgfx filtering source,
  mapped to ordered Editor presentation and common RHI ownership.

- [3DGS rendering and dependency study](../3dgs/references.md) — pinned
  GraphDeco PLY/CUDA viewer and gkNextEngine SOG/pass source comparison,
  mapped to an optional KimPeanutEngine Gaussian module.
- [Terrain PCG source and algorithm study](../terrain/references.md) — Pangolin,
  HTerrain data ownership, modern erosion/wind research, and typed operator
  boundaries for the proposed terrain authoring module.
- [Sakura graphics reference](../graphics/sakura_reference.md) — backend-independent device, render-graph, and cache boundaries.
- [Sakura render-graph analysis](../render/render_graph/sakura_analysis.md) — pinned source study of the frontend, phase chain, executor, resource pools, deferred sample, ray-query sample, and KimPeanut adopt/modify/reject decisions.
- [gkNextEngine rendering reference](../graphics/gknext_reference.md) — Vulkan-first rendering, GPU-driven techniques, runtime/editor integration, and validation.
- [RHI design material](../graphics/rhi_design_material.md) — critical synthesis of RHI abstraction trade-offs.

## Study rules

1. Pin the question to one subsystem before studying another engine.
2. Read the reference repository's actual source, preferably headers first, and record the branch or revision studied.
3. Extract the design pattern and its trade-offs; do not copy implementation or assume the reference's constraints fit KimPeanutEngine.
4. Map the result to a concrete KimPeanutEngine module, owner, and data flow.
5. Record the conclusion in `docs/`, then update the affected design ledger or TODO.

Sakura and Piccolo remain the closest architectural references. gkNextEngine is the closest reference for Vulkan-first runtime rendering, modern GPU submission, complete render workflows, and validation. bgfx remains useful for cross-API contract questions.
