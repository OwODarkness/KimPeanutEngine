# Real-time GI reference study

Study date: **2026-12-05**. Question: how to grow this engine's raster pipeline
into bounded diffuse GI, through persistent world-space irradiance, without a
second scene/resource owner or assuming a missing compute API.

## Screen-space precedent

Inspected actual Godot source at commit
`49a5bc7b616bd04689a2c89e89bda41f50241464` (tag `4.4.1-stable`):
[`servers/rendering/renderer_rd/shaders/effects/ssil.glsl`](https://github.com/godotengine/godot/blob/49a5bc7b616bd04689a2c89e89bda41f50241464/servers/rendering/renderer_rd/shaders/effects/ssil.glsl).
It consumes depth levels and normal data, reprojects samples to previous-frame
color, and includes edge/radius handling. Adopt explicit sample validity and
depth/normal rejection. Here GI0 provides a current diffuse-only source and
GI3 accumulates its own irradiance; directly sampling final previous beauty
would mix specular and prior GI. Its compute bindings are not an API template
for this engine's currently fragment/RT recorder.

## GI3 temporal adaptation

Inspected gkNextEngine at revision
`4ba5b7cd106c282e7ed166ff853aeea87b392680`:
[`Process.NativeTemporalReproject.comp.slang`](https://github.com/gameknife/gkNextEngine/blob/4ba5b7cd106c282e7ed166ff853aeea87b392680/assets/shaders/Process.NativeTemporalReproject.comp.slang)
and [`Process.TemporalPostFilter.comp.slang`](https://github.com/gameknife/gkNextEngine/blob/4ba5b7cd106c282e7ed166ff853aeea87b392680/assets/shaders/Process.TemporalPostFilter.comp.slang).
Its compatible history sampling, luminance moments and neighborhood constraints
inform GI3. Here the history is diffuse irradiance, not final beauty; previous-
view surface depth comes from our existing G-buffer, and each renderer generation
owns separate banks. Reuse fragment/graph submission contracts rather than its
compute/bindless bindings. No source copied.

Local small-emitter experiments showed that treating a random bright sample as
a lighting change biases energy. GI3 therefore uses variance-aware bounds and
cached scene/material/light/environment revision rejection for real changes;
motion, coverage and compatible-tap support control remaining reuse. See the
[GI3 evidence](../../../.spec/journal/2026-12-05-render-gi3.md) for the failed
experiments and final local noise/energy measurements.

## Independent geometry coverage

[Epic's Lumen technical documentation](https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-technical-details-in-unreal-engine)
describes screen-first tracing followed by geometry tracing, and a separately
maintained surface representation for hit lighting. Adopt the separation of
screen visibility, off-screen geometry and hit radiance. Do not import its
surface cards, Nanite dependency or asset assumptions into this first release.
The local conclusion is to bring minimal existing-BVH tracing into GI5, not
claim a screen-populated cache solves unseen lighting. This ordering is our
engineering adaptation, not a prescribed Lumen implementation sequence.

## Irradiance and visibility

Primary algorithm reference:
[Majercik et al., Dynamic Diffuse Global Illumination with Ray-Traced Irradiance Fields, JCGT 2019](https://jcgt.org/published/0008/02/01/).
The source-backed design pattern is probe irradiance plus distance information
and visibility-aware receiver interpolation. This is distinct from storing
surface radiance or integrating glossy reflections.

Inspected actual NVIDIA RTXGI-DDGI source at commit
`f33e496ca31b3f0eec1c4e2cbaa8bb620e337fa6` (`main` at retrieval):

- [`rtxgi-sdk/include/rtxgi/ddgi/DDGIVolumeDescGPU.h`](https://github.com/NVIDIAGameWorks/RTXGI-DDGI/blob/f33e496ca31b3f0eec1c4e2cbaa8bb620e337fa6/rtxgi-sdk/include/rtxgi/ddgi/DDGIVolumeDescGPU.h)
  separates probe geometry/ray budgets, hysteresis, bias and optional movement/
  classification state.
- [`rtxgi-sdk/shaders/ddgi/Irradiance.hlsl`](https://github.com/NVIDIAGameWorks/RTXGI-DDGI/blob/f33e496ca31b3f0eec1c4e2cbaa8bb620e337fa6/rtxgi-sdk/shaders/ddgi/Irradiance.hlsl)
  combines neighboring probes with distance-moment visibility and irradiance
  lookup. Adopt visibility-aware interpolation; tune bias/weighting using our
  fixtures rather than transplanting its empirical constants or minimum weights.

The local GI5 design deliberately starts with one fixed volume, Graphics-owned
textures and the existing Vulkan RT scene. No SDK integration or source copying
is authorized by this plan; respect the source license. Scrolling/relocation,
multi-volume policy and multi-bounce feedback are not inherited by implication.

## Screen-probe integration and temporal stability

GI4 inspected RTXGI's
[`ProbeOctahedral.hlsl`](https://github.com/NVIDIAGameWorks/RTXGI-DDGI/blob/f33e496ca31b3f0eec1c4e2cbaa8bb620e337fa6/rtxgi-sdk/shaders/ddgi/include/ProbeOctahedral.hlsl)
for octahedral addressing and Filament's
[`CubemapSH.cpp`](https://github.com/google/filament/blob/v1.56.0/libs/ibl/src/CubemapSH.cpp)
for SH integration/convolution conventions. Local quadrature and constant-field
tests establish our normalization; these references do not prove our visibility.

For static and moving-camera shaking, inspected actual pinned implementations:

- [Falcor SVGFPass.cpp](https://github.com/NVIDIAGameWorks/Falcor/blob/759aad033ff610fb0d82c74f7e0a508d0096d5f2/Source/RenderPasses/SVGFPass/SVGFPass.cpp)
  feeds a selected spatial-filter output back into reprojection; its
  [reprojection shader](https://github.com/NVIDIAGameWorks/Falcor/blob/759aad033ff610fb0d82c74f7e0a508d0096d5f2/Source/RenderPasses/SVGFPass/SVGFReproject.ps.slang)
  separates geometric history validity from a zero illumination sample.
- [Three.js TemporalReprojectNode](https://github.com/mrdoob/three.js/blob/7f139c64ff15ba457833cabccd4aa8c7216f8ee8/examples/jsm/tsl/display/TemporalReprojectNode.js)
  accepts external history. The shared denoiser's
  [stochastic SSR example](https://github.com/mrdoob/three.js/blob/7f139c64ff15ba457833cabccd4aa8c7216f8ee8/examples/webgpu_postprocessing_ssr_stochastic.html)
  explicitly connects its denoised output as that history. This is a component
  topology reference, not a claim that its SSGI demo uses the same wiring.
- [Q2RTX aSVGF](https://github.com/NVIDIA/Q2RTX/blob/f2526e9a165949f66e91e82f0d63aa7bb2567b4d/src/refresh/vkpt/shader/asvgf.glsl)
  separates sparse low-frequency indirect illumination and geometry-guided
  filtering. Its low-frequency history strategy differs from Falcor feedback.

Adaptation: reuse the existing submitted history owner and vertical GI filter,
with a probe-sized clamp footprint and valid finite zero-hit diffuse estimates.
No source copied or third-party denoiser dependency added. Local noise, bias,
motion and cost measurements remain necessary; upstream results are not ours.

## Engine ownership mappings

[Engine reference index](../../engine-reference/README.md) and
[RenderGraph studies](../render_graph/references.md) remain the ownership guide.
Reuse the existing graph for stage/access semantics, history publication and
generation retirement; the external studies do not replace those contracts.
No external performance number is used as an acceptance result for this engine.
