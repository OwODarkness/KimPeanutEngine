# GI4 — Screen Probe Gather

**Status: proposed.** Depends on [GI3](GI3.md).

## Layout and directional storage

Start with a fixed 16×16 pixel tile grid, rounded up. Select a representative
actual G-buffer surface from a deterministic small candidate set in each tile;
store its position/normal/depth/identity. Empty tiles are invalid. Multiple
surface layers and adaptive append allocation are deferred. At discontinuities,
fallback to the retained GI3 per-pixel estimator rather than interpolating
through a wall or allocating an unbounded number of probes.

Each valid screen probe owns an 8×8 octahedral full-sphere directional radiance
tile. Integrating for a receiver uses hemisphere cosine weights and the
octahedral solid-angle Jacobian/normalized texel solid angles, not equal weights
by accident. Each atlas fragment traces one direction with the GI2 Hi-Z tracer
and samples GI0 L0. This gives independent 2D fragment writes with no scatter,
atomics or generic compute API. At 1080p: 120×68 probes ×64 = 522,240 potential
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

## Acceptance and decision

Test octahedral poles/seams, solid-angle integral of constant radiance (E=pi*L),
tile bounds, partial viewport tiles, empty probes and multi-surface rejection.
Inspect colored bounce, normal detail, thin geometry and motion on both APIs.
Compare GI4 and GI3 at matched viewport/source quality with trace count, image
error, unknown fraction, fallback rate, GPU and memory. Keep the GI3 tier if
screen probes do not improve the quality/cost trade-off. The world-cache stage
does not depend on pretending this optimization succeeded. No off-screen
coverage claim is allowed from this stage.
