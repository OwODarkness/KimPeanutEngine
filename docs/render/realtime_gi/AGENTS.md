# Real-time GI documentation guide

Read the [Render guide](../AGENTS.md), [architecture](PLANS.md), and the
selected [stage plan](TODO.md) before implementation. GI0–GI4 have scoped
implementation evidence; GI4 acceptance and GI5 remain open. Documentation alone is not
runtime evidence.

- Render owns diffuse-transport policy, budgets, probe/history state, logical
  resources, and pass declarations. Graphics owns GPU allocation, execution,
  synchronization and retirement. Asset/Resource supply processed material data.
- Reuse the compiled graph, submitted-transform history, temporal UV convention,
  prepared assets, capture routing, and existing RT scene/resource owners.
  Do not add a second scene, general mutable GI context, or native API types.
- Keep stages independently switchable and measured. Distinguish screen-only GI
  from independently refreshed world probes; report the actual tracing mode.
- Keep path tracing disabled while developing and validating real-time GI, as
  explicitly requested by the user. Map-only comparisons request queries off;
  Cornell area-shadow comparisons explicitly request Vulkan ray queries on.
  Record the effective mode. Independent world-probe tracing is a separate capability.
- Debug Vulkan validation proves correctness. RelWithDebInfo proves performance.
  Use canonical textured Sponza, a controlled bounce fixture and Sponza-259;
  preserve PT as the reference and retain OpenGL's supported fallback.
- Record implementation in the central [spec](../../../.spec/specs/render-realtime-gi.md)
  and dated journals. Update the roadmap only from collected evidence.
