# Real-time GI roadmap

**Status: GI0–GI5 opt-in implementations with scoped validation; GI4/GI5 acceptance remains open.**
Parent: [Render roadmap](../TODO.md). Design: [PLANS](PLANS.md).
Spec: [execution contract](../../../.spec/specs/render-realtime-gi.md).
Current [GI4 review](.review/GI4.md): F1–F3 corrected with scoped evidence; broader acceptance remains open.

| Stage | Status | Exit evidence required |
| --- | --- | --- |
| [GI0](.plan/GI0.md) | Implemented; scoped checks passed | Diffuse/emissive inputs, exact zero-confidence parity on both APIs, activation/rollback and three optimized 300-GPU-frame pairs; [evidence](../../../.spec/journal/2026-12-05-render-gi0.md) |
| [GI1](.plan/GI1.md) | Implemented; scoped checks passed | RG32F hierarchy, odd/orthographic/sky cross-API parity, resize and static 1080p p95 0.095232 ms; [evidence](../../../.spec/journal/2026-12-05-render-gi1.md) |
| [GI2](.plan/GI2.md) | Implemented; scoped checks passed | One-bounce color bleed, off identity on both APIs, bounded traversal oracle and 3×300-frame pairs; 8-ray cost exceeds the proposed GI3 budget; [evidence](../../../.spec/journal/2026-12-05-render-gi2.md) |
| [GI3](.plan/GI3.md) | Implemented; scoped checks passed | Submitted history, motion/revision rejection, local RMS noise −75.8%, three matched 300-frame pairs; proposed cost/memory and full motion-quality gates remain open; [evidence](../../../.spec/journal/2026-12-05-render-gi3.md) |
| [GI4](.plan/GI4.md) | Opt-in implementation; acceptance open | Directional probes, masked fallback, recurrent filtered history and Vulkan area shadows; local noise improves, first optimized pair regresses; [evidence](../../../.spec/journal/2026-12-05-render-gi4.md) |
| [GI5](.plan/GI5.md) | Opt-in implementation; acceptance open | Independent PT-off Vulkan updates, visibility-aware atlases, fixed-camera off-screen bounce, camera retention, OpenGL fallback and isolated rollback; [evidence](../../../.spec/journal/2026-12-05-render-gi5.md) |
| GI6 | Deferred; overview only | Decide wider BVH miss fallback and optional software/SDF path from coverage/capability evidence |
| GI7 | Deferred; overview only | Separate multi-bounce transport/convergence design and energy/staleness acceptance |

Order: GI0 → GI1 → GI2 → GI3 → GI4 → GI5. GI5 may prototype its
independent ray/hit-lighting path after GI0 while screen work proceeds, but the
combined tier cannot be accepted before its dependencies. This does not call
for parallel agents or concurrent builds.

- [x] Record the proposed seven-stage sequence, source-backed adaptation,
  concrete designs through GI5, and validation policy (2026-12-05).
- [x] Implement GI0 and freeze controlled GI-off/reference inputs (2026-12-05).
- [x] Implement GI1 conservative Hi-Z with PT off (2026-12-05); no GI estimator enabled.
- [x] Implement GI2 half-resolution SSGI and scoped hit/miss/thickness checks (2026-12-05).
- [x] Implement GI3 temporal irradiance with GI2 as its measured baseline (2026-12-05).
- [x] Implement GI4 directional screen-probe sharing and submitted filtered feedback.
- [x] Implement GI5's bounded independent world producer and unknown-screen resolve.
- [x] Profile the committed static GI5 tier: screen fallback dominates Sponza;
  64-sample area visibility dominates Cornell; [bottleneck evidence](../../../.spec/journal/2026-12-05-render-gi5-bottlenecks.md).
- [x] Implement bounded shared traversal and independent area-shadow reconstruction;
  retain screen budgets and 64-sample fallback. The 16-sample half-resolution
  shadow tier includes a noise correction; [implementation/checks](../../../.spec/journal/2026-12-05-render-rtgi-optimization.md).
- [ ] Close optimization acceptance: frozen traversal parity, matched 64-sample
  shadow quality/motion checks and three optimized performance pairs. Live tests
  were closed at user request before these final measurements.
- [ ] Close GI5 quantitative thin-wall/edge/motion quality, dirty-response latency,
  three matched 1080p performance pairs, GPU failure injection and live shader reload.
- [x] Resolve [GI4 review F1–F3](.review/GI4.md): dynamic history invalidation,
  consistent known-energy/coverage bounds and actual RT-consumer demand.
- [ ] Close GI4 moving-camera/reference bias, three matched optimized pairs,
  cost/payload budgets and final cross-API/fixture acceptance.
- [ ] Close GI3's proposed ≤3 ms GI cost / ≤128 MiB payload and full motion-quality
  gates; the eight-ray tier does not meet the cost/memory budgets.
- [ ] Close quantitative physical thin-wall leakage/reference-image acceptance;
  the retained historical Cornell PT image is a qualified visual reference only.
- [ ] Close each selected stage's affected RenderGraph/resource/activation gates
  before relying on it. RG6's open moving-workload/normal-close gates and RG7/RG8
  remain tracked in the [graph roadmap](../render_graph/TODO.md); this program
  does not mark them complete or lift the Shader Sandbox deferral.
- [ ] Establish a measured 1080p quality tier; budgets are proposed until sampled.
- [ ] Promote a stage to accepted only with journaled runtime and visual evidence.
