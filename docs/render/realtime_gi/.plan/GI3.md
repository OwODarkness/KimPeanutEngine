# GI3 — temporal irradiance and disocclusion

**Status: implemented with scoped evidence (2026-12-05).** Depends on [GI2](GI2.md).
See the [journal](../../../../.spec/journal/2026-12-05-render-gi3.md).
The default eight-ray tier improves measured static noise; the proposed total
GI cost/memory budgets and full motion-quality acceptance remain open.

## State and reuse

The screen GI owner stores ping-pong half-resolution irradiance, luminance
moments/history length and the previous selected receiver's depth, normal and
stable identity. Target formats and actual byte counts are fixed before coding;
reuse the existing guide/identity packing where precision is sufficient.
TAA's history color is not GI history. Reuse temporal motion calculations and
submitted-transform snapshots, not TAA's pass state or its scene-wide reset
heuristic without inspection.

Reproject the selected **full-resolution receiver**, then find a compatible
previous half-resolution receiver. Apply previous-minus-current top-left motion,
remove jitter once, compare previous-view depth against the previous guide,
and verify identity/normal/plane distance. Do not compare current depth in one
view directly to previous depth in another. Bilinear history sampling checks
each tap; invalid taps contribute zero confidence, not a different surface.

Reject outside UV, invalid motion, disocclusion, identity generation changes,
camera cuts and incompatible radiometric/layout versions. Reset or sharply
reduce history on direct-light/environment/material revisions; rigid motion
uses per-surface tests where available, while unknown occluder changes trigger
conservative rejection. Changing a light must not leave a bright trail for the
normal steady-state history length. Cache revision checks rather than hashing
the complete world each frame.

## Accumulation and submission

Clamp valid history against a depth/normal-compatible current neighborhood
with variance-aware luminance limits; accumulate irradiance and moments in
linear HDR. Start with maximum 16 effective samples and history weight ≤0.9,
lowered for low coverage, large motion and luminance changes. Confidence and
sample age are separate. No evidence means fallback, not indefinitely frozen
history. Use a deterministic rotating direction sequence tied to accepted
frames. Freeze phase for numerical captures.

After tracing, resolve history before spatial reconstruction. Advance read/write
indices and phase only on accepted submission. Resize, reload, enable/disable,
failed recording, rollback and teardown follow the isolated owner lifecycle;
never consume a candidate's partial output after failure. Final scene TAA stays
after GI composition, with its own feedback; test combined lag explicitly.

## Acceptance

Unit tests cover UV/jitter/depth conventions, compatible-tap selection,
disocclusion, cuts, light change, history clamp, rejected submission and resize.
Graph/activation tests cover independent candidate state and resource retention.
Runtime captures/clips cover camera pan/rotation, a moving rigid occluder and
point-light on/off in the controlled fixture and Sponza on both APIs. Compare
raw GI2 against GI3 under the same sample budget, and record noise reduction,
ghosting, convergence delay and p50/p95 costs. Meet the proposed GI3 budget and
0.5 s step response or record the failing quality tier. Static beauty alone
cannot close this stage.

## Implemented tier

Opt in with `pipeline/gi3.renderpipeline`. Defaults retain eight rays / 64
iterations / 8 m from GI2, with maximum history age 16 and weight 0.9. Public
`temporal_enabled` and `rotate_sequence` parameters provide raw and frozen
controls. The existing GI0 composition and GI2 spatial passes remain consumers.
Setting requested_mode=0 on this diagnostic root is an identity path that
retains its resources; use the ordinary raster/GI1 root for a no-SSGI-work control.

`TemporalIrradiancePass` owns two half-resolution four-attachment targets:
RGBA16F E/confidence, RGBA16F log-luminance moments/age/reuse weight, RGBA16F
octahedral world normal / current-view depth / selected receiver code, and
RGBA8_UNORM identity. Both targets total 29,030,400 bytes (27.686 MiB) at 1080p.
History read/write imports use the existing `frame_extent_shift=1` contract;
targets, validity and phase belong to each isolated renderer generation.

Reprojection uses G-buffer normal W's previous-view surface depth, including
the previous rigid transform. Subtract current jitter and restore previous
jitter once. Each history tap checks identity, previous-view depth, normal and
receiver-plane distance; an exact real-receiver match takes precedence over
nominal half-cell interpolation. Half-grid lookup uses the full-resolution
2×2 footprints, including odd extents. No current evidence returns fallback.

Compatible current neighborhoods and log-luminance variance constrain history.
Motion, missing taps and low coverage reduce reuse. Actual radiometric changes
reset through cached scene/material/light/environment revisions. Do not infer
a lighting change from an isolated bright Monte Carlo sample: that experiment
biased small-emitter energy and was removed. The final controlled patch mean
is within 0.5% of the independent higher-ray screen reference.

LightWorld owns its drain revision; the existing frame input transports the
value. Mesh/material revisions are reused, so the normal path does not scan
or hash all meshes/lights. Structural edits reset history. Actual rigid pose
updates retain guides and banks, cap reuse at 0.5 for four accepted updates and
continue per-tap rejection; continuous rigid animation refreshes that cap.
This conservative global reactivity replaces whole-history resets on every
pose update; local dirty-visibility tracking remains future work. See the
[GI4 correction review](../.review/GI4.md).

Diagnostics: `ssgi_temporal`, `ssgi_history_length`, `ssgi_history_weight`,
`ssgi_temporal_confidence`. Only recorded, accepted submissions swap banks and
advance the sequence; failures invalidate pending reuse. TAA remains independent.

Scoped evidence: 248 affected tests; Vulkan point-light/occluder/camera-cut
checks; OpenGL motion and injected-failure restoration; textured Sponza with
and without TAA; preserved base-color output. In a stationary Cornell back-wall
patch, four phase samples reduce temporal RMS from 0.228588 to 0.055236
(75.8%). This is quantized screen-estimator evidence, not matched PT error.

Three rebuilt RelWithDebInfo Vulkan 1080p Sponza pairs use 120 warm-up and 300
distinct GPU frames per mode. GI2 GPU graph p95 is 11.776–12.503 ms; GI3 is
12.091–12.859 ms. Differences of paired p95 values are +0.315–0.376 ms, not
per-frame delta percentiles. Tracing alone still exceeds the proposed ≤3 ms
total GI budget. The conservative added logical target payload versus the
current raster root is 138,240,816 bytes (131.837 MiB), including source MRT,
SSGI/history and Hi-Z; it also exceeds the proposed 128 MiB payload budget.

No fresh PT run, full-rate motion clip/ghosting metric, timed end-to-end 0.5 s
step response or isolated GI CPU-preparation p95 is claimed. These remain
quality-tier gates alongside physical thin-wall leakage and independent
off-screen lighting. The journal separates preliminary failed clamp/lower-ray
experiments from the final accepted implementation evidence.
