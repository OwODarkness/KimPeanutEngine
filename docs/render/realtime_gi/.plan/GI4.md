# GI4 — Screen Probe Gather

**Status: implemented as an opt-in tier; quality/cost acceptance remains open.**
Depends on [GI3](GI3.md). [Execution evidence](../../../../.spec/journal/2026-12-05-render-gi4.md).
The [GI4 review](../.review/GI4.md) records corrected history, energy-bound and consumer-demand findings.

## Layout and directional storage

Start with a fixed 16×16 pixel tile grid, rounded up. Select a representative
actual G-buffer surface from a deterministic small candidate set in each tile;
store its position/normal/depth/identity. Empty tiles are invalid. Multiple
surface layers and adaptive append allocation are deferred. At discontinuities,
fallback to the retained GI3 per-pixel estimator rather than interpolating
through a wall or allocating an unbounded number of probes.

Each valid screen probe owns a 16×16 octahedral full-sphere directional radiance
tile. Integrating for a receiver uses hemisphere cosine weights and the
octahedral solid-angle Jacobian/normalized texel solid angles, not equal weights
by accident. Each atlas fragment traces one direction with the GI2 Hi-Z tracer
and samples GI0 L0. This gives independent 2D fragment writes with no scatter,
atomics or generic compute API. At 1080p: 120×68 probes ×256 = 2,088,960 potential
directions/frame before invalid-tile rejection. Report work actually launched;
the GI3 fallback cost is additional and must be bounded/measured.

Filter direction tiles with wrap-correct octahedral addressing and confidence;
do not bilinearly sample into an adjacent probe's tile. Integrate irradiance
for each receiver normal, then gather only compatible nearby probe anchors
using plane/depth/normal/identity tests and normalized valid weights. Reject
large offsets; similar normals on opposite sides of a thin wall do not prove
visibility. A failed gather uses current GI3/fallback under explicit coverage.

Gather first writes a half-resolution validity/quality mask. The retained GI2
trace shader then traces only receivers rejected by that mask, with an early
branch for accepted receivers; combine these current estimates before GI3's
temporal resolve. Do not compute a complete GI3 trace image unconditionally and
call the added probe pass a trace reduction. No GPU work-list readback is needed.
Worst-case fallback still covers the full half-resolution receiver set and is
included in the hard ray/step budget and acceptance timings.

## Temporal and ownership rules

`ScreenProbeGather` owns layout and atlas descriptors; the graph schedules
placement, trace, integration/gather and screen temporal resolve. Screen GI
retains the final irradiance history. Initially do not also temporally accumulate
directional probe atlases, which would compound lag and complicate reprojection.
Probe placement remains view-dependent and is regenerated from current surfaces;
atlas slot number alone is never treated as a persistent world identity.
Changing tile/direction resolution invalidates affected state and prepares a
new renderer generation. No CPU surface-position readback is required.

## Implemented transport and stability

`pipeline/gi4.renderpipeline` schedules placement, directional tracing,
octahedral angular filtering, SH9 integration, half-resolution gathering and
an R8 per-receiver acceptance mask. The existing GI2 tracer preserves gathered
MRT values and traces only rejected receivers. Shared traversal constants keep
the ordinary and probe estimators aligned. SH integration stores known radiance
and known-mask coefficients separately; unknown directions retain the local
fallback without renormalizing the surviving hits. Gather bounds known energy
and coverage together when the SH mask overshoots. A stable hashed azimuth per
tile decorrelates neighboring probes; GI3's accepted-frame phase controls rotation.

Gathered receivers use wider geometry-guided spatial/clamp footprints. GI4
feeds the existing vertical-filter result back into temporal reprojection;
TemporalIrradiancePass owns its two RGBA16F banks under the same submitted-only
index as the guide/moment history. This replaces the former vertical transient,
adding one half-resolution HDR target in net logical storage, with no extra
draw or second temporal accumulation. GI3 retains its original route. A valid
diffuse receiver with no known hit still accumulates its finite fallback
estimate; sample validity and known coverage are separate.

Vulkan Cornell uses the authored rectangular emitter with deterministic 8×8
area quadrature and per-sample ray-query visibility in both beauty and diffuse
source lighting. Path tracing remains disabled. OpenGL retains its supported
center-map approximation and is not a matched area-shadow reference. Rectangle
lights stay in the existing global cluster list until extent-aware culling exists.

At the initial 64-direction/8-fallback-ray setting, the matched six-capture
Cornell feedback test reduced wall/floor temporal RMS by 31.5% /
58.5%, with mean irradiance changes of −5.5% / −13.8%. This is a local stability
result, not unbiased physical-reference acceptance. One guarded optimized
1080p Sponza pair measured graph GPU p50 11.801 → 13.744 ms and p95
12.437 → 14.775 ms (GI3 → GI4). GI4 is slower in that pair. Three complete
matched pairs and quantitative moving-camera/reference quality remain open.
The subsequent user-requested quality increase uses 256 probe directions and
16 fallback rays. Compared with stabilized 64/8, six fixed-camera Cornell
captures reduce wall/floor RMS by another 61.2% / 43.0%, with local mean changes
of −0.27% / −3.98%. The user also observed a visual improvement. This does not
establish unbiased PT equivalence or eliminate all moving-camera noise.
The conservative added logical texture payload is about 184.94 MiB, exceeding
the proposed 128 MiB budget. Keep GI3 available; do not promote GI4 by default.

## Acceptance and decision

Test octahedral poles/seams, solid-angle integral of constant radiance (E=pi*L),
tile bounds, partial viewport tiles, empty probes and multi-surface rejection.
Inspect colored bounce, normal detail, thin geometry and motion on both APIs.
Compare GI4 and GI3 at matched viewport/source quality with trace count, image
error, unknown fraction, fallback rate, GPU and memory. Keep the GI3 tier if
screen probes do not improve the quality/cost trade-off. The world-cache stage
does not depend on pretending this optimization succeeded. No off-screen
coverage claim is allowed from this stage.
