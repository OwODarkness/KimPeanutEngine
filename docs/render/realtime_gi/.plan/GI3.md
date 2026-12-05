# GI3 — temporal irradiance and disocclusion

**Status: proposed.** Depends on [GI2](GI2.md).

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
