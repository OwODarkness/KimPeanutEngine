# GI5 — world-space irradiance field

**Status: opt-in implementation; scoped runtime checks passed, full acceptance open.** Depends on GI0's source/hit-lighting semantics and the
GI1–GI4 screen tier for combined resolve. This is the concrete endpoint of the
current plan. It includes a small independent Vulkan BVH tracing path from the
user's Stage 6; a general SDF system remains deferred.
Execution: [GI5 journal](../../../../.spec/journal/2026-12-05-render-gi5.md).
Current [quality/performance validation](../../../../.spec/journal/2026-12-06-render-gi5-validation.md)
closes controlled PT-off shadow/isolation and 1080p measurements. Full-quality
Sponza GPU/CPU budgets and the area-tier payload budget fail; GI5 stays opt-in.

## Initial implementation boundary

The opt-in roots are `pipeline/gi5.renderpipeline` and the controlled
`pipeline/gi5_cornell.renderpipeline`. Both force PT off and omit unused PT
history imports. The authored origins are (-15.5, -1.5, -15.5) at 1 m for
Sponza, and (-7.75, -.75, -7.75) at .5 m for Cornell/off-screen fixtures.
Fixed counts remain 32×12×32. Boundaries fade; these are deliberate authored
volumes, not automatically inferred complete scene coverage.

WorldIrradianceCache owns accepted scheduling and immediate dirty invalidation;
WorldIrradiancePass owns two irradiance/distance atlas pairs, ray scratch,
and a half-resolution receiver query; FrameContext owns streaming buffer uploads.
Border evaluation
is fused into each atlas convolution. Oldest-first cyclic scheduling preserves
its cursor on dirty geometry/light epochs; continuous changes must not restart
at probe zero and starve the rest of the field. Camera-neighborhood preference
and local dirty bounds remain later scheduling refinements.

The existing hit decoder and direct-light shader source have an independent
world entry point/variant. It emits one-hit diffuse L0 with one uniformly chosen
admitted light and at most one analytic visibility ray. It does not execute the
PT bounce loop, primary-hit cache or progressive image history. Up to 1,024
light records use separate bounded frame storage; the shared 64 KiB geometry /
material table retains its ABI and 128-light compatibility tail. No camera
cluster lookup supplies off-screen lights.

World queries select the same nearest full-resolution receiver in each half
cell as GI4. Gather and masked SSGI replace only their unknown contribution
with confidence-weighted E_world/pi. Mode 3 requests the field; unsupported
APIs retain mode 2 with fallback reason 2. Missing scene buffers during loading
retain screen GI with reason 3, then switch to world updates once ready.
Ordinary camera movement/cuts do not invalidate the field.

Semantic captures: `world_irradiance`, `world_distance`, `world_coverage`,
`world_probes` (receiver-adjacent probe placement/classification), and
`world_rays`. Graph metrics report update/ray caps, attempted initialization,
dirty count, age, admitted/omitted lights and logical/native texture bytes.
Attempted initialization is not a count of GPU-classified valid probes.
GI5 acceptance remains pending until the journal contains actual runtime,
off-screen response, capability fallback, quality and cost evidence.

## Representation: fixed world volume first

Implement a DDGI-style, visibility-aware irradiance **field**, not a surface
card cache and not a hash of previous screen pixels. Begin with one authored,
axis-aligned fixed volume covering the Sponza test area: initial dimensions
32×12×32 = 12,288 probes, 1 m spacing. Exact origin is chosen against the loaded
fixture's bounds and recorded with captures; lattice span is 31×11×31 m.
Coverage outside the volume fades to the documented screen/environment fallback.
Camera-following clipmaps, scrolling, sparse hashing and arbitrary volume
overlap are later optimizations with separate identity/retirement tests.

For each probe store:

- Directional diffuse irradiance in an octahedral tile: 6×6 interior, 1-texel
  seam-correct border, RGBA16F, two atlas generations for read/write.
- Directional distance first/second moments: 14×14 interior + border, RG32F,
  two atlases. Distances are in world meters, clamped to a configured maximum.
- Validity/classification (never initialized, valid, embedded/backface dominated,
  invalidated), confidence, and last accepted update. Use GPU classification
  output plus a CPU-owned accepted scheduling record uploaded through existing
  frame storage; do not pack unbounded frame IDs into half floats.

For 12,288 probes, irradiance payload is 12 MiB and distance payload 48 MiB
including both copies. A regular 128×96-probe atlas arrangement gives 1024×768
irradiance and 2048×1536 distance targets. Metadata and bounded scratch are
additional, with exact descriptor footprints required. No hidden full-size
per-frame-in-flight duplication is assumed; report the real physical backing
and retained activation generations. GI5's total budget includes the screen tier.

## Independent ray and hit-lighting producer

1. Reuse `RayTracingScene` BLAS/TLAS, geometry/material sections and reference
   table. Broaden its current `path_tracing_enabled` table/light preparation
   demand to the explicit GI consumer while PT is **off**. AS build/update
   dependencies are graph-declared even when ray-query shadows are off.
2. Add a small GI ray-generation/closest-hit/miss shader family through the
   existing `DispatchRays` and RT storage-texture contract. There is no need
   to add general compute dispatch or walk native backend objects from Render.
3. Trace 128 rotated, near-uniform full-sphere directions per selected probe,
   up to 20 m initially. Store hit L0, signed/backface status and distance into
   a scratch atlas indexed by selected probe and ray. Misses sample environment
   only when a completed world trace confirms no geometry within the chosen
   range; the finite-range environment approximation is reported separately.
4. At a hit, reconstruct section/material/UV and **diffuse** direct lighting plus
   emission. Reuse existing PT material decoding/light semantics where valid,
   extracting only currently shared shader operations; do not reuse PT's
   progressive accumulation, bounce loop or per-camera primary-hit cache.
   Start with one uniformly sampled enabled admitted analytic light per hit,
   unbiased `1/pdf` weighting and one bounded shadow ray; zero lights is valid.
   Light selection must never simply truncate a prefix. Optional sky lighting
   at the hit needs its own sampled visibility ray and declared ray budget.
   Keep it disabled until that path is implemented and tested.
5. Reuse admitted light record encoding and report omitted authored lights.
   RG6's **camera-view clusters cannot be queried as an off-screen/world-probe
   light grid**. Initially sample the complete admitted light list; a new
   world-space light sampler requires evidence and its own focused ownership.
   High variance with 259 lights is an explicit quality risk, not a license to
   omit lights or add ambient fills.

The result is one-hit diffuse transport: probe → directly lit/emissive surface,
or probe → environment. Rays never recursively query the previous irradiance
field at the hit. That feedback belongs to GI7. GI5 remains ray traced, but its
probe count/update budget is independent of viewport pixel count and PT SPP.

## Scheduling and update passes

Initial steady-state budget: 512 probes/frame ×128 = 65,536 primary rays,
plus at most one analytic shadow ray per hit; any sky visibility rays are
counted separately. Full volume refresh takes 24 accepted frames at that budget.
This is work accounting, not a predicted GPU time. Expose hard caps on probe
updates, directions, distance and secondary rays; reject allocation/budget
overflow before submission.

Use a deterministic CPU schedule over known fixed probe positions: dirty/never
initialized probes first, then oldest probes, with a bounded preference for the
current camera neighborhood. Aging prevents starvation. Start with whole-volume
dirty invalidation on geometry/light revisions when localized revision bounds
are unavailable. Dirty values lose confidence immediately, not after their
next scheduled update. Do not clear all world probes on ordinary camera motion.

Trace selected probes → fragment convolution/blend → octahedral border update
→ query for screen resolve. Each blend fragment gathers the selected probe's
ray scratch; distance moments use normalized positive directional weights.
Irradiance convolution preserves the solid-angle normalization. Unselected
texels copy the previous accepted atlas into the new one; account for this
full-atlas bandwidth, rather than assuming sparse updates are free. Selected
probe metadata/index lists use RG6's bounded read-only frame storage. No GPU
append allocator, CPU ray readback or blocking counter query is required.

Begin with irradiance and distance history weight 0.8, but use zero/low weight
on initialization, dirty revisions or large changes. At a 24-frame refresh
period, ordinary 0.8 hysteresis alone cannot meet a 0.5 s dirty-response target.
Measure response separately from settled stability; do not hide that latency
under average FPS. Embedded/backface-dominated probes remain invalid initially;
invalidating them may leave holes. Relocation is a follow-up within GI5 only
if holes block the controlled-scene acceptance, with bounded offsets and
additional visibility tests; do not silently accept a mostly invalid volume.

## Visibility-aware receiver query

Find the eight surrounding probes for a normal/view-biased surface point.
Combine trilinear position weights, normal-facing preference, validity/age
confidence and visibility from directional distance moments. For distance `r`
beyond mean `mu`, a starting visibility bound is
`variance / (variance + (r-mu)^2)`, with nonnegative variance and stable epsilon.
Moments are a visibility approximation, not proof against thin-wall leakage;
test bias, spacing and rejection together. Probe centers inside solids are not
valid fallback samples. If all weights vanish, return confidence zero.

Sample irradiance in the receiver-normal direction and normalize accepted
weights. Fade at volume boundaries; do not clamp outside receivers to the last
probe. A world query contains near and far transport. Blend it with the screen
estimate in the **same** irradiance domain using quality confidence;
never add full screen GI to full world GI. Initial policy prefers validated
screen hits and fills unknown transport with valid world estimates, retaining
GI4's directional coverage masks. For an unknown cosine-weighted direction,
use the low-frequency substitute `E_world(receiver_normal)/pi`; never interpret
an irradiance octahedral texel as incoming radiance along that direction.
This gives known screen energy plus the unknown cosine-weighted fraction of
world irradiance, with an explicit directional approximation. The same solid
angle cannot be counted twice. Without a valid world field, use the existing
diffuse fallback for that fraction. The GI3-only fallback can blend whole
complete estimates by quality confidence but must label its coarser coverage.

## Lifecycle, controls and diagnostics

`WorldIrradianceCache` owns copied volume parameters, schedule, reset reasons
and CPU validity. `WorldIrradiancePass` owns logical persistent atlas handles;
Graphics owns native images/AS
and safe release. Import previous/current atlases and scratch with exact graph
permissions. Publish updated indices, ages and epochs only after accepted
submission. Failed update frames keep the previous accepted field; newly dirty
lighting remains invalid rather than resurrected. Candidate activation/rollback
uses distinct writable atlases and explicit memory admission.

Controls: requested/effective mode, volume origin/counts/spacing, updates/frame,
rays/probe, trace distance, hysteresis, normal/view bias, max age, freeze updates,
and reset. Capability selection is explicit: Vulkan RT provides independent
world updates; OpenGL keeps the supported screen tier. Frozen screen-derived
observations never masquerade as equivalent world coverage.

Diagnostics: probe positions/validity, irradiance and distance atlases, probe
age/dirty state, update/ray counts, backface fraction, receiver weight/coverage,
screen-versus-world contribution, reset/fallback reason, memory, and separate
AS/trace/hit-lighting/blend/border/query GPU scopes. Reuse graph inspection and
semantic capture; no backend scraping. Probe debug drawing is optional to the
transport path but required for placement/coverage inspection.

## Ordered work packages and exit evidence

1. **GI5.1 volume/ABI and lifetime:** layout, atlas addressing, exact budgets,
   accepted-only schedule, invalidation and isolated generation tests.
2. **GI5.2 independent producer:** PT-off shared scene tables and AS scheduling,
   constant-radiance/miss tests and textured hit-material/direct-light parity.
3. **GI5.3 convolution/visibility:** constant environment gives E=pi*L,
   distance moments are finite/correct, octahedral borders do not cross probes,
   embedded probes reject, interpolation and boundary fallback are numerical.
4. **GI5.4 integration:** directional screen/world resolve, camera-cut screen
   reset with valid world retention, light/geometry dirty rejection, live reload,
   resize, rollback, failed submission and normal shutdown through existing owners.
5. **GI5.5 acceptance:** colored-bounce Cornell, thin-wall/door fixture, canonical
   textured Sponza and Sponza-259. Turn a known off-screen light on/off while
   holding the camera fixed; record valid world updates and visible receiver
   response without requiring that light's surface to enter the screen.
   Also move/rotate the camera, move an occluder, cross volume edges and test
   cold/dirty versus settled workloads. Capture base color to prove materials
   stayed resident; no extra fill lights replace missing indirect transport.

Run scoped numerical/owner/graph/activation/RT contract tests and Debug Vulkan
validation before optimized measurements. OpenGL world-mode request must report
the intended capability fallback without allocations or crashes. Apply the
[shared validation/budget contract](../PLANS.md#validation-and-budgets): match
conditions, count AS/hit-lighting costs and compare quality/response, not only
FPS. World mode with PT off must actually show world RT active in stats.
Promote GI5 only after independent refresh, visibility, coverage and resource
lifetime are demonstrated; a static cached screenshot does not satisfy it.
