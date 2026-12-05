# Real-time GI roadmap

**Status: GI0 implemented and scoped correctness/performance verified; GI1 next.**
Parent: [Render roadmap](../TODO.md). Design: [PLANS](PLANS.md).
Spec: [execution contract](../../../.spec/specs/render-realtime-gi.md).

| Stage | Status | Exit evidence required |
| --- | --- | --- |
| [GI0](.plan/GI0.md) | Implemented; scoped checks passed | Diffuse/emissive inputs, exact zero-confidence parity on both APIs, activation/rollback and three optimized 300-GPU-frame pairs; [evidence](../../../.spec/journal/2026-12-05-render-gi0.md) |
| [GI1](.plan/GI1.md) | Proposed | RG32F backend/format contract, conservative hierarchy, odd sizes and cross-API depth parity |
| [GI2](.plan/GI2.md) | Proposed | Visible one-bounce color bleed, bounded trace work, correct hit/miss classification and bilateral edges |
| [GI3](.plan/GI3.md) | Proposed | Submitted-only history, motion/disocclusion/lighting rejection, stable images and measured GI3 budgets |
| [GI4](.plan/GI4.md) | Proposed | Directional screen probes, edge fallback, quality/cost comparison against GI3 |
| [GI5](.plan/GI5.md) | Proposed | Independent Vulkan world updates, visibility-aware interpolation, off-screen response, bounded memory/refresh and lifetime evidence |
| GI6 | Deferred; overview only | Decide wider BVH miss fallback and optional software/SDF path from coverage/capability evidence |
| GI7 | Deferred; overview only | Separate multi-bounce transport/convergence design and energy/staleness acceptance |

Order: GI0 → GI1 → GI2 → GI3 → GI4 → GI5. GI5 may prototype its
independent ray/hit-lighting path after GI0 while screen work proceeds, but the
combined tier cannot be accepted before its dependencies. This does not call
for parallel agents or concurrent builds.

- [x] Record the proposed seven-stage sequence, source-backed adaptation,
  concrete designs through GI5, and validation policy (2026-12-05).
- [x] Implement GI0 and freeze controlled GI-off/reference inputs (2026-12-05).
- [ ] Implement GI1 conservative Hi-Z; do not enable an unimplemented GI estimator.
- [ ] Close each selected stage's affected RenderGraph/resource/activation gates
  before relying on it. RG6's open moving-workload/normal-close gates and RG7/RG8
  remain tracked in the [graph roadmap](../render_graph/TODO.md); this program
  does not mark them complete or lift the Shader Sandbox deferral.
- [ ] Establish a measured 1080p quality tier; budgets are proposed until sampled.
- [ ] Promote a stage to accepted only with journaled runtime and visual evidence.
