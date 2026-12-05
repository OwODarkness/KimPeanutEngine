# Current RTGI traversal and area-shadow reconstruction

Baseline: `5ef166e`; measured [bottlenecks](../journal/2026-12-05-render-gi5-bottlenecks.md).
User authorizes both fixes. Path tracing stays disabled, including reference
checks; deterministic 64-sample raster area visibility is the shadow oracle.

## Boundary and ownership

Shared screen traversal stays in `screen_space_gi.frag`, used by ordinary,
masked and screen-probe rays. Keep 256 probe directions, 16 fallback rays,
existing step limits, identity/facing/depth checks and terminal classifications.
Use bounded non-unrolled loops; retain ray arithmetic and geometric tests. Validate numerical boundaries and frozen-sequence
captures before attributing a speedup.

Area visibility gets a focused Render `AreaShadowPass`, using the common raster
recorder and existing shared TLAS. It owns half-resolution raw visibility and
two submitted history banks with normal/depth/selection/identity guides.
Lighting borrows current reconstructed visibility for both beauty and diffuse
source. Orchestration only selects/delegates/schedules. No second scene, native
API in Render, SDK import or per-frame GPU wait.

The first optimized consumer is exactly one enabled shadowed rectangle, Vulkan
ray queries and sufficient sampled bindings. Multiple area lights, unsupported
capabilities, nonparticipating pipelines and failed geometric upsampling retain
the deterministic 64-sample path. No area light is silently omitted. Glossy
receivers retain the reference path where a scalar visibility approximation is
unsuitable. Graph imports/permissions, diagnostics, candidate isolation and
submitted-only history commits remain explicit.

Trace 16 stratified members of the existing 8×8 emitter grid per half receiver,
cycling the complete 64-member quadrature over four accepted frames. Reconstruct
with spatial geometry/identity weights and motion-reprojected, clamped history.
Camera cuts, topology/material/light changes and rigid occluder updates reject
stale visibility. Direct unoccluded area integration remains the current 8×8
quadrature; both output lighting domains consume the same visibility estimate.
New shadow history payload is reported explicitly; existing proposed GI5 memory
acceptance is not silently increased.

## Evidence and acceptance

- [ ] Preserve trace budgets and oracle/frozen-sequence behavior; quantify any
  boundary differences rather than claiming exact equivalence from compilation.
- [ ] Validate shadow scheduling, capability/multiple-light fallback, independent
  target ownership, resize, rejected submission and dirty epochs with focused tests.
- [ ] Debug Vulkan normal validation: Cornell static/camera/occluder/light changes;
  canonical textured Sponza base-color/scene-color; OpenGL supported fallback.
- [ ] Compare reconstructed shadow images to the same-camera 64-sample raster
  reference at stable and newly dirty states, without exposure adjustment. Inspect
  contact/penumbra detail and temporal fluctuation; do not trade new noise for FPS.
- [ ] Rebuild RelWithDebInfo, compare three guarded windows per condition at
  matched budgets/modes; no builds/tests during sampling. Report graph/pass CPU
  and GPU p50/p95, actual RT modes, residency, payload and remaining limits.

## References and local adaptation

Inspected Godot Hi-Z source at `5ba7e0ac415f3c73859c42241a0c4c174f7d29a1`:
its depth reduction is backend/representation specific; retain this engine's
linear RG32F interval oracle rather than importing Godot's max-depth rule.
Inspected Falcor `SVGFReproject.ps.slang` at
`759aad033ff610fb0d82c74f7e0a508d0096d5f2`: motion reprojection, depth/normal
compatibility and moment/history confidence inform the shadow owner. NVIDIA
SIGMA source/README at `5a28bc77a81d47915c87a6e883559926730733ab`, read in the
bottleneck study, likewise separates per-light visibility and reconstruction.
Reuse local GI history math/accepted-frame conventions, but keep shadow history
independent: indirect-GI accumulation does not filter direct shadows. No source
was copied and no external engine dependency is introduced.
