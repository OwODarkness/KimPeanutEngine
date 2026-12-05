# GI0 — inputs, composition and baseline

**Status: implemented; scoped correctness/performance verified, 2026-12-05.** Parent: [architecture](../PLANS.md).
Goal: define what is being transported before implementing a tracer.

## Work and ownership

1. Extend the existing lighting pass to output a second, diffuse-only `L0`
   source target while preserving its original output when GI is off. Reuse
   each light's attenuation and evaluated shadow visibility; do not run a
   second all-lights shading pass merely to split the output. Source radiance
   is view independent, linear HDR, and excludes specular/ambient/GI/fog.
2. Route emissive material values into an explicit G-buffer attachment or
   equivalent typed source input, then beauty and L0. Check MRT limits and
   target/instancing/shader ABI on both backends. No new emission is inferred
   from bright textures. Start with authored constant emissive values.
3. Split diffuse fallback and specular IBL at lighting's existing owner. Add a
   separate GI composition pass before height fog/TAA/tone map. No GI-off graph
   needs an extra copy. A test constant irradiance produces `rho_d/pi * E` once.
4. Reuse top-left UV, previous-minus-current unjittered motion, positive view
   depth and stable surface identity. Document reconstruction for Vulkan and
   OpenGL clip depth and for orthographic cameras. Unsupported camera modes
   report a tier fallback; they never reuse mismatched history.
5. Define copied GI settings and versioned feature parameters: Off/SSGI/
   ScreenProbes/WorldIrradiance, ray/step/distance budgets and history controls.
   Report requested/effective modes, unknown coverage and reset reasons.
   Allocation/layout changes prepare a new generation; cheap scalar changes
   follow existing recording-only activation semantics where applicable.

## Proposed resources and contract

`DiffuseSourceRadiance` uses RGBA16F at full viewport; alpha carries validity,
not another lighting multiplier. `DiffuseIrradiance` uses RGB plus confidence.
The source lives only for the current frame. Sampled source and composite
output must be distinct resources. Publish semantic diagnostic views for source,
irradiance, confidence and composed result through existing capture routing.

Current material/lighting output behavior has limitations. New emissive beauty
is an intentional change in emission-authored fixtures; preserve and measure
GI-off parity on non-emissive canonical Sponza and explicitly baseline emissive
fixtures. Do not call that fix a GI speedup or hide it in an identity assertion.

## Acceptance and checks

- Non-emissive GI-off canonical Sponza matches the prior frame on both APIs;
  no GI-only producer runs or history is allocated.
- Source contains diffuse direct + authored emission, excludes specular and
  postprocessing; rotating the view at fixed surface/light leaves it unchanged.
- Constant-irradiance, metallic receiver, IBL replacement, AO interaction,
  emission, and PT bypass have numerical contract checks.
- Capture source/base color/normal/motion and composed color after residency.
  Record GPU/MRT bandwidth cost separately; run only affected lighting, target,
  shader ABI, graph/compiler/activation and capture tests.

## Implemented use and limits

Select `pipeline/gi0.renderpipeline` to enable the input/composition diagnostic
path with zero confidence; ordinary roots explicitly set `gi_inputs=false`.
`pipeline/gi0_constant.renderpipeline` with `level/gi0_inputs.level` is the
controlled constant-irradiance fixture. It is not an implemented GI estimator.
GI0 roots force path tracing and ray-query shadows off; Runtime settings are
also explicitly disabled and checked during validation.

The existing lighting program has a `diffuse_inputs` shader variant; its MRT
bundle contains beauty, diffuse L0 and the existing diffuse fallback radiance.
The new Core transient `formats` array accepts 1–8 ordered color formats,
mutually exclusive with legacy `format`. Graphics retains allocations and
generation-safe retirement. The emissive G-buffer adds 8 bytes/pixel to all
raster frames; the opt-in GI0 bundle/constant producer adds 32 bytes/pixel of
transient payload. Pool/rollback/AS residency is additional, not that payload.

Public controls live at component `raster/lighting`: `irradiance_r/g/b`,
`confidence`, `requested_mode` (0 Off, 1 SSGI, 2 ScreenProbes, 3 WorldIrradiance),
`rays`, `steps`, `trace_distance`, and `history_samples`. Copied settings are
bounded; all requested estimators currently resolve to Off. Metrics expose
requested/effective mode, fallback (1 = estimator not implemented), unknown
coverage (1 = no transport estimate), and reset reason (0 = no GI history).
The constant producer is explicitly a test input even when its confidence is 1.

Semantic screenshots: `diffuse_source`, `diffuse_irradiance`, `gi_confidence`.
RGB diagnostics map linear HDR with componentwise `L/(1+L)` into the existing
sRGB capture target; confidence is grayscale. They require the GI0 input path.
Existing base-color, world-normal and motion views retain their meanings.

Both APIs show exact GI-off/zero-confidence Sponza parity with TAA jitter held
off. The controlled source matches byte-for-byte across APIs; rollback restores
the original fixture image exactly. Three optimized Vulkan pairs use the native
120-frame warm-up and 300 distinct GPU frames per mode. Constant-irradiance and
composition pass GPU p50 are approximately 0.0205 and 0.0276 ms at 1201×685;
these are input-path costs, not GI tracing performance or 1080p acceptance.
The unconditional sixth-to-seventh G-buffer attachment timing delta was not
isolated against an optimized pre-GI0 binary. Full GI quality/60 Hz gates remain
with later stages. Normal interactive shutdown remains unverified.

Commands, binary identities, image checks, failures/corrections and detailed
timings are in the [GI0 journal](../../../../.spec/journal/2026-12-05-render-gi0.md).
