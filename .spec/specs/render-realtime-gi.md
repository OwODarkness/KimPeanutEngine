# Real-time diffuse GI through world-space irradiance

- Status: active; planning complete and GI0–GI3 implemented with scoped validation
- Owner: Render
- Parent TODO: [GI roadmap](../../docs/render/realtime_gi/TODO.md)
- Design: [overview](../../docs/render/realtime_gi/overview.md), [architecture](../../docs/render/realtime_gi/PLANS.md)
- Planning journal: [2026-12-05](../journal/2026-12-05-render-realtime-gi-plan.md)

## Objective

Provide a practical raster diffuse-GI route through world-space irradiance caching,
using the user's Hi-Z → half-resolution SSGI → temporal → screen-probe →
world-cache sequence. Keep later SDF/BVH expansion and multi-bounce work at
overview scope. Subsequent implementation requests add GI0 inputs/composition,
GI1 conservative depth, GI2 screen tracing/reconstruction and GI3 submitted
irradiance history. GI4 adds screen-probe sharing, recurrent filtered feedback
and finite-area Vulkan source shadows. GI5 remains unimplemented; full temporal/world quality
tiers and the proposed GPU/payload budgets are not yet accepted.

## Pre-GI0 state and ownership decision

Baseline `503e936` has clustered direct lighting, G-buffer motion/identity,
submitted history, TAA, graph/activation/capture, and Vulkan PT/AS owners.
It has no implemented SSGI/world irradiance cache or common compute dispatch.
Current HDR mixes direct/specular/ambient; diffuse L0 and GI composition need
explicit source contracts. The existing emissive constant is not a raster
G-buffer output. Current color formats lack RG32F.

Operation: define transport, frame resources, history/cache lifecycle and
acceptance through GI5. Candidates inspected: Render's existing lighting,
temporal, targets, graph and ray-scene owners; Graphics recorder/bindings.
Placement: a focused `docs/render/realtime_gi` submodule because transport and
persistent probe policy are broader than graph mechanics or direct lighting.
Implementation reuses those owners, keeping cohesive GI algorithms/state local
to a focused Render family and native resources below Graphics. No module
dependency or lifetime changes occur in this documentation task.

## Scope and invariants

Concrete GI0–GI5 plans specify inputs, math, formats, passes, owner, limits,
failures, capability fallback, correctness and performance acceptance. Minimal
Vulkan BVH tracing moves into GI5 so world refresh is independent of the screen.
General SDF, glossy GI and multi-bounce transport remain deferred.

Linear HDR irradiance excludes receiver albedo. No beauty feedback, double IBL,
or screen/world double counting. Submitted-only progress, isolated writable
generations, one shared scene/AS owner and Graphics retirement remain required.
PT remains a reference; OpenGL retains an honestly labelled supported screen tier.

## Stages and planning acceptance

- [x] Inspect current owners and source-backed external precedents.
- [x] Explain the supplied sequence and independent-refresh dependency.
- [x] Create overview, architecture, roadmap and GI0–GI5 stage designs.
- [x] Define matched quality, motion, off-screen, memory and timing acceptance.
- [x] Link from Render/project indexes and record Level 0 validation.
- [x] Implement GI0 after the user's request; [execution evidence](../journal/2026-12-05-render-gi0.md).
- [x] Implement GI1 with scoped cross-API/1080p evidence; [journal](../journal/2026-12-05-render-gi1.md).
- [x] Implement GI2 with scoped Cornell/cross-API/reference/performance evidence;
  [journal](../journal/2026-12-05-render-gi2.md). The 8-ray tier exceeds the future GI3 budget.
- [x] Implement GI3 with scoped submitted-history/motion/noise/performance evidence;
  [journal](../journal/2026-12-05-render-gi3.md). Proposed GPU/payload budgets fail.
- [x] Implement GI4 as an opt-in tier with scoped runtime/stability evidence;
  [journal](../journal/2026-12-05-render-gi4.md). Quality/cost acceptance remains open.
- [x] Implement GI5 as an opt-in independent world field with scoped runtime evidence;
  [journal](../journal/2026-12-05-render-gi5.md).
- [ ] Complete GI4/GI5 quality, response, cost and remaining lifetime acceptance gates.

## Validation and risks

Planning: Level 0, Markdown links/anchors, design consistency, placement evidence
and whitespace diff. No build or runtime claim. Future implementation follows
the [GI acceptance contract](../../docs/render/realtime_gi/PLANS.md#validation-and-budgets).
Budgets are proposals; RT hit shading/light variance, thin-wall visibility,
MRT bandwidth, dirty refresh latency and generation memory remain measured gates.
