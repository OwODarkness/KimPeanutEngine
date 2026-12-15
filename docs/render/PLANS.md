# Render Module Plans

**Status: active.** This page defines the Render module's architecture and
maps its focused submodule plans. It is not a stage-by-stage implementation
plan; concrete stage designs live in each submodule's `.plan/` directory.

## Module architecture

Render owns the policy of what to draw and how to schedule it. It consumes
value-only source data and processed Resource artifacts, creates API-neutral
pipeline and binding descriptions, and submits them through Graphics/RHI.

```text
Gameplay source values
        ↓
Render source registries and immutable snapshots
        ↓
RenderWorld / materials / cameras / pass schedule
        ↓
API-neutral PipelineDesc, targets, bindings, commands
        ↓
Graphics/RHI GPU resources and backend execution
```

Ownership remains deliberately split:

- Asset owns asset identity, decoding, and CPU-side asset lifetime.
- Resource converts CPU assets into render-ready CPU artifacts and does not
  own GPU objects.
- Render owns scene policy, material interpretation, pass dependencies, frame
  data, and logical target selection.
- Graphics/RHI owns GPU allocation, API translation, synchronization, and safe
  destruction.

The current frame policy is the compiled R3 render graph. R4 is the proposed
consumer-driven extension for ray tracing: it first closes the clean-baseline
and graph-correctness gates, then adds the minimum Graphics and graph contracts
required by one selected RT consumer.

R1.2–R1.5 removed deferred-pass implementation, duplicated pass order,
Asset/Resource preparation, and source/scene ownership from `RenderSystem`.
The facade now combines only composition/frame lifetime, focused collaborators,
and the typed Editor presentation capability. The compiled graph is the pass
schedule while the coordinator owns scene preparation.

## Render-wide stage plans

- [3D particles](../gameplay/.plan/GP10.md#rendering) — opt-in
  additive sprite pass. Gameplay simulates emitters and Render batches the
  latest immutable samples against opaque depth before tone mapping.

- [Lightweight many-light rendering](.plan/many-lights.md) — proposed
  bounded point and spot sampling for crowded RG6 cells. Sparse cells and
  global lights stay exact. [Experiments](../../.spec/specs/render-many-lights.md)
  start with a dungeon lit by 1,000 candles.

- [Lightweight cluster geometry](cluster_geometry/overview.md) — proposed
  compatible offline cluster hierarchy, GPU valid-cut selection and resident
  indexed indirect rasterization into the existing G-buffer. [Architecture](cluster_geometry/PLANS.md)
  and [CG0-CG7 plans](cluster_geometry/overview.md#subtasks) separate cooking,
  RHI prerequisites, CPU oracle, GPU consumer, integration and acceptance.

- [Aurora GI](realtime_gi/overview.md) — opt-in real-time diffuse lighting
  combines screen probes with independently traced world irradiance on Vulkan.
  Screen Probe GI is selectable separately. [Architecture](realtime_gi/PLANS.md)
  and [acceptance](realtime_gi/TODO.md) cover both tiers.

- [Shader Sandbox](.plan/shader-sandbox.md) — [Shader Lab](.plan/SL1.md#command-loop)
  runs single-shader tests, captures a live SSAO filter for A/B replay, and
  measures linear GI source and irradiance. [Render profiles](../../mcp/README.md#render-profiles)
  compare launch intent to a submitted graph observation. Render owns experiments and
  private graphs. Graphics owns native readbacks and completion.

- [Render graph completion overview](render_graph/overview.md) — implemented RG1
  foundations and RG2 measurement/inspection, plus designs for external declarations, safe
  reload, draw scheduling, clustered lights and agent-usable strategies.
  RG1--RG8 concrete plans stay in the graph submodule; existing R5/R6/R7
  acceptance remains independent.

- [R7 — Raster image quality](.plan/R7.md) — planned spatial SSAO,
  motion/history contracts, native-resolution TAA, and exponential height fog;
  closes affected R5 gates first and keeps R6 PT reconstruction separate.
  Reflection probes, SSR, and volumetric fog remain follow-up decision gates.
  See the [TAA + local AA strategy](.plan/R7.3-taa-local-aa.md) for moving thin geometry.
  The [WebGL 2 budgeted SSAA study](.plan/R7.3-webgl2-budgeted-ssaa.md) covers
  crop selection, true spatial samples before TAA, and the Many Conveyor results.

- [R6 — Interactive path tracing and temporal reconstruction](.plan/R6.md) —
  active low-SPP moving-camera denoising, multi-light GPU attribution and
  evidence-gated optimization; retains progressive Beauty and R5 correctness
  prerequisites. Includes Nsight findings and conditional experiments selected
  by measured GPU cost.

- [R1 — RenderSystem responsibility split](.plan/R1.md) — characterize and
  reduce the current facade/renderer/resource/lifecycle coupling without
  introducing a render graph.
- [R1.2 — deferred renderer and pass-owned state](.plan/R1.2.md) — move the
  current deferred renderer's targets, pass state, environment/shadow policy,
  recording, and cleanup behind one concrete collaborator while preserving the
  R1.1 facade and frame behavior.
- [R1.3 — fixed pass declaration/execution unification](.plan/R1.3.md) — use
  one immutable typed sequence for logical validation, renderer invocation,
  conditional capture conversion, and optional external terminal composition;
  do not introduce graph algorithms.
- [R1.4 — ready asset ingestion and Render bootstrap removal](.plan/R1.4.md) —
  prepare one immutable CPU asset/artifact catalog before Render initialization,
  remove Render-side loading/processing and the unused path queue, and preserve
  current GPU cache ownership.
- [R1.5 — facade hardening and R1 evidence](.plan/R1.5.md) — move source/scene
  preparation behind one stable coordinator, replace the raw Editor graphics
  context with a typed presentation bridge, narrow target/metrics access, and
  close R1 with cross-backend evidence.
- [R2 — adaptive render spatial index](.plan/R2.md) — one renderer-facing
  `RenderSpatialIndex` boundary with `Flat` / `Bvh` / `Auto` strategies and
  workload instrumentation, so where visibility culling happens and what
  structure backs it can change without touching pass policy. **Design only, not
  authorized for implementation.**
- [R3 — render graph foundation](.plan/R3.md) — evolve the fixed declaration
  into a Render-owned compiled dependency graph, prove raster parity, then add a
  portable resource-state plan and Graphics-owned non-aliasing transients.
  **R3 complete and closed (2026-09-18); the compiled plan is the schedule and
  R3.7's extensions closed as a gate.**
- [R4 — ray-tracing foundation and render-graph integration](.plan/R4.md) —
  selected ray-query directional hard-shadow visibility and closed the
  validation-clean raster gate; R4.1 hardened graph write/binding/transition
  semantics, R4.2 defines the API-neutral Graphics RT contract, R4.3–R4.5 bring
  the imported/scheduled TLAS into hybrid lighting, and R4.6 attempts a dedicated
  Cornell Box RT-pipeline validation with area-light sampling, diffuse indirect
  lighting, and accumulation. See the [R4.6 stage plan](.plan/R4.6.md) and
  [R4.6 spec](../../.spec/specs/render-r4-6-cornell-path-tracing.md).
  **R4.5 evidence remains open; Cornell fixture acceptance is recorded, while
  general scene shading remains open.** The
  [scene-driven RT follow-up](.plan/R4.6-general-scene.md) defines common
  geometry/instance/section/material/light inputs and optional execution policy;
  [R4.6 review](.review/R4.6.md) records the live Sponza baseline.
- [R4.7 — general path-tracing optimization](.plan/R4.7.md), with its
  [GPU strategy extension](.plan/R4.7-gpu.md) — proposed GPU
  visibility/primary-hit/AS improvements and CPU table/binding/preparation
  reuse at unchanged scene-independent lighting quality. Optional budget
  settings are measured separately. See the [source review](.review/R4.7.md)
  and [acceptance spec](../../.spec/specs/render-r4-7-path-tracing-performance.md).
- [R5 — Render configuration, graph execution, and ownership](.plan/R5.md) —
  refreshed against the current general-scene PT renderer: independent settings,
  consumer demand and failure semantics precede typed graph execution and
  pass-family extraction. Preserve R4.7 scene/binding reuse and Graphics
  retirement. GPU tuning is paused. Concrete stage designs: [R5.0 baseline
  freeze](.plan/R5.0.md) and [R5.1 settings, demand and failure](.plan/R5.1.md).
  The
  [dated source recheck](.review/R5.md#baseline-refresh--2026-09-27) records
  current evidence and remaining baseline gates.
- [issue-9.7 — Sponza quality and throughput](.plan/issue-9.7.md) — correct
  texture minification and bound texture, descriptor, visibility, and static-
  shadow costs through Resource, Render, and Graphics ownership boundaries.

## Focused submodules

| Submodule | Architecture | Roadmap | Stage plans |
| --- | --- | --- | --- |
| Material System | [PLANS](material_system/PLANS.md) | [TODO](material_system/TODO.md) | [`.plan/`](material_system/.plan/) |
| Deferred PBR | [PLANS](deferred_pbr/PLANS.md) | [TODO](deferred_pbr/TODO.md) | [`.plan/`](deferred_pbr/.plan/) |
| Render Capture | [PLANS](render_capture/PLANS.md) | [TODO](render_capture/TODO.md) | [`.plan/`](render_capture/.plan/) |
| Render Scene | [PLANS](render_scene/PLANS.md) | [TODO](render_scene/TODO.md) | [`.plan/`](render_scene/.plan/) |
| Render Graph | [PLANS](render_graph/PLANS.md) | [TODO](render_graph/TODO.md) | [R3](.plan/R3.md), [R4](.plan/R4.md) |
| Real-time GI | [PLANS](realtime_gi/PLANS.md) | [TODO](realtime_gi/TODO.md) | [GI0–GI5](realtime_gi/PLANS.md#stage-designs) |
| Cluster Geometry | [PLANS](cluster_geometry/PLANS.md) | [TODO](cluster_geometry/TODO.md) | [CG0-CG7](cluster_geometry/PLANS.md#stage-designs) |

## Module references

- [Overview](overview.md) — module entry point and document map.
- [Design](design.md) — ownership, frame policy, and pipeline seam.
- [Lifecycle](lifecycle.md) — initialization, frame work, and teardown.
- [Dependencies](dependencies.md) — allowed dependency directions.
- [Risks](risks.md) — known limits and validation gaps.
- [Usage](usage.md) — runtime capture and validation workflow.

## Graph execution and pass ownership

The concrete facade reduction work is defined by [R5.2](.plan/R5.2.md) and
[R5.3](.plan/R5.3.md): graph-owned execution and typed resources, followed by
cohesive pass-family methods/state/struct extraction. The graph remains the
single dependency/execution authority; pass owners retain persistent caches and
record through typed graph context.

The [owner-boundary follow-up](../../.spec/specs/render-owner-boundaries.md)
applies submitted-only progress, one resolved frame mode, common environment
ownership and owner-reported texture footprints. The durable flow is described
in [design](design.md#frame-preparation-and-submitted-progress).

## Water tank

The optional `pipeline/water.renderpipeline` root pairs with
`level/water_tank.level`. It presents a procedural tank using the scene
camera. There are no G-buffer exports. Physics supplies a two-step frame
plan, the prescribed body motion and the shallow water kernel under
`asset/shader/physics/`. The Physics target has no Render or RHI dependency.

Render uses the prepared programs of this pipeline and its existing fullscreen
mesh. The graph binds three fixed-size RGBA16F targets owned by WaterTankPass.
The first step reads accepted history and writes scratch. The second reads
scratch and writes the candidate state sampled by the surface pass. Only a
successful submission publishes the candidate and commits the simulation
clock. Camera or viewport changes leave the simulation grid intact.

Use `predict.parameters.freeze_frame` to reproduce an impact. Zero animates.
Values 1 through 359 advance from startup at 60 simulation frames per second
and hold that frame. The `predict` graph metrics expose the phase in
milliseconds, the history validity, cell count and texture payload in bytes.
See the [water tank study](../../.spec/specs/water-tank.md).

## Transparency and underwater lighting

The `raster/transparent.renderpipeline` fragment loads the lit HDR target
and draws blended StandardPbr sections from far to near. The shader
multiplies the albedo texture by the material's RGBA tint, rejects fragments
behind opaque depth and preserves destination alpha. This is unlit,
straight-alpha blending. Section sorting cannot resolve intersecting triangles.
The opaque depth view belongs to the frame, so it stays out of persistent
material bindings. The pass owns its three culling pipelines.

The `transparent` root tone maps the result directly. The `underwater` root
instead pairs it with the existing Physics wave solver and a wave paddle
variant. WaterTankPass binds the accepted simulation candidate, camera,
HDR, depth, albedo and normal views for `render.water_volume`. The shader
reconstructs positions inside a pool bounded by ±1 world unit. It estimates
reflection, RGB refraction, absorption, shafts and caustics in screen space.
The pool bounds and lamp belong to this Cornell fixture. Occluded and
offscreen surfaces are unavailable for secondary rays.
[Fixtures and verification](../../.spec/journal/2026-12-12-transparent-water.md)

## Rectangular PT emitters

Scene-authored rectangular PT emitters reuse the local-light source lifecycle
with copied half axes. Render packs a finite emitter into the existing PT
light record and samples its surface per path sample/bounce; Graphics retains
GPU ownership. Punctual-only scenes retain cached primary direct lighting.
Raster currently uses the center-point approximation. The authoring and
transport limits are documented in [usage](usage.md#rectangular-path-tracing-light).

## Layering rule

Read this file for Render-wide architecture. Read a submodule `PLANS.md` for
that submodule's architecture and policy. Read `.plan/<stage>.md` for concrete
stage design. Read the submodule `TODO.md` for current work status. Read the
central `.spec/journal/` entry for what actually happened.
