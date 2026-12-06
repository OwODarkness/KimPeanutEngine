# Real-time GI architecture

**Status: GI0–GI5 implemented with scoped evidence; GI4/GI5 acceptance and budgets remain open.** Parent: [Render plans](../PLANS.md).
Entry: [overview](overview.md). Acceptance ledger: [TODO](TODO.md).

## Existing foundation and missing operations

Pre-GI0 source baseline: `503e9362ad902b1a5e32a6916a34220996a5c786`.
The inspected owners establish these reuse boundaries:

| Operation | Existing candidates inspected | Decision |
| --- | --- | --- |
| Scene/material/light inputs | `render_world`, `material_system`, `light/light_gpu_data`, `ray_tracing/ray_tracing_scene` | Reuse prepared snapshots and encodings; no GI-owned asset loading or duplicate TLAS |
| Temporal motion | `temporal_reprojection.h`, `submitted_transform_history.h`, `passes/temporal_aa_pass.h` | Reuse UV/jitter and submitted-frame semantics; GI owns separate estimates, moments and reset policy |
| Pass execution/activation | `render_pass_declaration.cpp`, `render_graph`, `pipeline_activation` | Extend native GI contracts and feature fragments; use isolated candidates, not shared writable histories |
| Logical targets | `renderer_frame_targets.h`, `render_target.h`, graph transients | GI owners describe their persistent state; graph owns transient scheduling and Graphics owns physical resources |
| Execution capability | common `PipelineDesc`, `CommandRecorder`, `ray_tracing.h` | Fragment passes for GI1–GI4, existing `DispatchRays` for GI5; no general compute API required initially |
| Diffuse source and composition | `deferred_lighting.frag`, raster pipeline fragment | Extend lighting's own BRDF/light evaluation; do not sample final postprocessed SceneColor |

The common recorder has a compute **stage marker**, but no general compute
dispatch/pipeline contract. RG6 storage buffers are read-only. They are not a
writable append list, compute dispatch or GPU spatial hash. Current common
formats before GI1 lacked R32F/RG32F color targets. GI1 adds RG32F through Core
size metadata, Graphics mappings/capability checks, validation, shader/resource
processing and pipeline format parsing; existing enum ordinals remain stable.
Do not infer capabilities from a backend API's native support.

## Radiometric and composition contract

Store incident diffuse irradiance **E**, before receiver albedo, in linear HDR
scene units. For cosine-weighted samples, `E_hat = pi/N * sum(L_sample)`.
`L_sample` is validated-hit L0, confirmed-background radiance, or an explicitly
labelled substitute for an unknown direction; every launched sample has one term.
For uniform-sphere world-probe samples, convolve radiance with
`max(dot(n, direction), 0)` using the `4*pi/N` solid-angle weight.

`L0(hit)` is emitted radiance plus directly reflected **diffuse** light at the
hit. Reuse attenuation, shadow visibility and material decoding. Use a documented
view-independent Lambertian diffuse reflectance `rho_d`; exclude specular,
fog, exposure, tone mapping, selection outlines and all previous GI. GI0 now
exposes authored constant emissive material data in G-buffer attachment 6;
emissive textures remain a separate material feature. Source emission and emitted beauty each
enter their appropriate path once. Tiny-emitter importance sampling is deferred.

At the receiver:

```text
E_resolved = lerp(E_existing_diffuse_environment, E_GI, coverage_confidence)
SceneHdr = direct + emissive + rho_d/pi * E_resolved + existing_specular_IBL
```

Maintain the existing diffuse-environment/AO result as the zero-confidence
fallback. A GI estimate already accounts for visibility on its paths; do not
multiply it by full SSAO a second time. Material AO policy must be explicit and
matched in references. GI0 retains the current fallback as **diffuse radiance**,
including its existing scale and view-dependent Fresnel approximation, to avoid
division by zero at metallic/black receivers and preserve exact zero-confidence
parity. Composition is implemented as `beauty + c * (rho_d/pi * E - fallback)`.
A later estimator needing equivalent fallback irradiance must use a guarded
per-channel conversion. Direct light and specular IBL remain
separate. Never add full GI on top of full diffuse IBL.

Screen misses are classified, not all converted to skylight: confirmed
background samples may use environment radiance; leaving the screen, exhausting
the step budget and hidden geometry are **unknown**. Preserve the full sampling
denominator and a coverage estimate; do not renormalize only successful hits.
GI2–GI4 fill each unknown cosine-weighted sample with the local diffuse fallback
`E_fallback/pi`. GI5 can substitute `E_world(receiver_normal)/pi` there. This is
a low-frequency hemispherical approximation, not directional incident radiance
recovered from an irradiance field. Known screen terms plus the unknown weighted
fraction of world irradiance form one complete estimate. Composition confidence
then represents estimate validity/quality; do not multiply the known-energy sum
by coverage again. Report both coverage and confidence separately.

At GI0–GI4, source L0 excludes the current unoccluded diffuse IBL so that a
screen-space bounce does not propagate that approximation through walls.
GI5 may add a separately visibility-tested sky sample to hit diffuse lighting;
that is the first sky bounce at the hit, not cache-to-cache feedback.

## Owners and lifetime

Introduce a focused `render/gi/` policy family as implementation stages need it:
`ScreenSpaceGi` owns screen history/settings; `ScreenProbeGather` owns screen
probe layout/atlas policy; `WorldIrradianceCache` owns volume layout, update
schedule, validity and persistent atlas handles. Pass recorders stay under the
existing pass family. These names are proposed responsibilities, not a new
Runtime library or a shared writable context. Keep single-owner trace math and
filter constants local until a second actual consumer needs them.

`DeferredRenderer` composes these outputs and frame facts, without containing
marching, filtering, atlas addressing or history algorithms. `RayTracingScene`
remains the shared AS/scene-table preparation owner. Current AS demand resolves
PT and query shadows before preparation, including pipeline feature overrides.
Extend table demand when GI5 requires hit records with PT disabled. GI5 owns
its ray-generation and hit-lighting policy, not a
second progressive PT pass or integrator.

Persistent histories and world atlases are per-renderer-generation state,
imported into the graph with explicit read/write access and stage intent.
Commit ping-pong indices, probe ages and CPU schedules only after an accepted
submission. The next submitted frame reads the last accepted state; same-queue
ordering and graph transitions protect it. Rejected frames never publish a
partially updated cache. Do not overwrite in-flight data or reuse a writable
atlas across activation/rollback candidates. Graphics retains native ownership
and deferred destruction; no new per-frame WaitIdle or readback is allowed.

Viewport changes rebuild screen state; fixed world volumes can survive only
when scene identity, GI ABI and generation ownership remain compatible.
Camera cuts reset screen history but do not erase a correctly tagged world
field. Scene unload, incompatible pipeline/shader/material semantics or volume
layout changes invalidate/retire the relevant cache. Light/geometry changes
invalidate affected lighting immediately; start with conservative whole-volume
invalidation if no reliable dirty-region owner exists. Do not hash all scene
content on every frame; reuse existing revisions and cached signatures.

## Graph and capability policy

GI2 feature location: `asset/pipeline/features/realtime_gi/`.
Add versioned native pass contracts for hierarchy, source/tracing, temporal,
probe gather, world update and composition. Exact fixed/half/atlas extents come
from the owning descriptor at viewport/settings revision. The existing authoring
schema does not imply arbitrary extent expressions or mip-view writes. Use
explicit separate targets per Hi-Z level first; group them only through typed,
bounded provider contracts. No sampled/output alias in one pass.

Every pass declares the attachments it uses. RT world traces use
`RayTracingShader` stage/storage writes; blending/lookup use fragment-stage
sample reads/color writes. Dependencies include AS preparation whenever world
probes need it, independently of PT and ray-query shadow toggles.

| Requested tier | Effective capability behavior |
| --- | --- |
| Off | Existing raster graph, with GI-only producers/history absent |
| SSGI / screen probes | Vulkan and OpenGL fragment tier; missing required format/attachment support rejects the tier with a reported reason |
| World irradiance | Vulkan RT pipeline + AS/table/storage-image support; OpenGL reports unsupported and uses the requested documented screen fallback or Off |

Do not silently label screen reuse as world GI. A failed required GI producer
invalidates that candidate/frame path under existing failure semantics; an
authored fallback resolves explicitly. Stats expose requested and effective
mode, fallback reason and each active trace method. PT Beauty bypasses this
GI composition; a PT reference never accumulates raster GI again.

## Validation and budgets

Proposed 1080p acceptance budgets on the established RTX 4070 Laptop machine:

| Quantity | GI3 | GI5 |
| --- | --- | --- |
| Incremental GI GPU p95, all GI-dependent work | ≤3 ms | ≤5 ms including attributable AS preparation, hit lighting and probe blending |
| GI CPU preparation/recording p95 | ≤0.5 ms | ≤0.75 ms |
| Added live texture/buffer payload | ≤128 MiB | ≤256 MiB; AS residency/rollback generations reported separately and included in process totals |
| Selected 60 Hz tier total-frame p95 | ≤16.67 ms | ≤16.67 ms |
| Step-light response in controlled fixture | fresh visible estimate next accepted frame; 90% settled within 0.5 s | affected representative probes 90% settled within 0.5 s at 60 Hz |

Measure additional cost against an identical GI-off graph. Also compare
GI2 versus GI3, GI3 versus GI4 and GI4 versus GI5 at matched quality controls;
show image error/coverage and response time beside timings. A lower trace count
alone is not an optimization result. Capacity/response targets may fail at high
light variance: record the failure and choose an explicit revised quality tier.

For implementation, preview scoped CTest selections before running them:
affected hierarchy/trace/history/probe tests, direct RenderGraph/compiler/
activation/capture consumers, and Graphics format/RT contracts when changed.
No full CTest by default. Debug Vulkan validation plus canonical textured Sponza
base-color/scene-color captures is mandatory; OpenGL checks cover supported tiers.
Inspect a controlled diffuse Cornell fixture with an analytic point source and
colored walls, a thin-wall/door fixture, camera translation/rotation, rigid motion,
light on/off, resize, rejected submissions, reload/rollback and normal shutdown.
Use actual fixture contents and matched materials; do not assume an analytic PT
area light has a raster-equivalent emitter or introduce fills to hide GI defects.

Reference comparisons use converged PT with matching light/material support and
diffuse transport/debug AOVs where available. Total beauty includes other
differences and is insufficient by itself. Use a deterministic sequence, linear
HDR error captures and masks; proposed controlled diffuse ROI median relative
error ≤20% (exclude near-zero denominators) and thin-wall dark-side leakage
≤5% of the lit-side mean. Compare residuals to PT where physical indirect light
is nonzero. Investigate rather than masking failed regions; general Sponza
quality requires visual inspection and temporal clips as well.

Performance: rebuild RelWithDebInfo and launch the matching visible GUI outside
the sandbox on desktop Default. Record commit/dirty state, binary/config/API,
validation state, GPU/driver, viewport, fixture/camera, actual PT/query/world RT
modes, light set, residency, probe ages and budgets. No concurrent builds/tests.
Warm until assets and relevant histories/probes settle, then collect at least
three paired windows of 120 distinct completed GPU frames per mode. Reject
minimized/nonadvancing samples; retain delayed GPU frame IDs and p50/p95.
Measure cold/dirty refresh separately from settled cache cost. Capture under
`save/screenshots/validation/*.png`; never commit logs, binaries or captures.

## Stage designs

- [GI0: source and composition contracts](.plan/GI0.md)
- [GI1: conservative Hi-Z](.plan/GI1.md)
- [GI2: half-resolution SSGI](.plan/GI2.md)
- [GI3: temporal irradiance](.plan/GI3.md)
- [GI4: screen probes](.plan/GI4.md), [current review](.review/GI4.md)
- [GI5: world-space irradiance](.plan/GI5.md)

GI6/SDF and GI7/multi-bounce have overview scope only. They need new concrete
plans and acceptance evidence before implementation.
