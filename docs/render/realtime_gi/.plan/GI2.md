# GI2 — half-resolution screen-space diffuse GI

**Status: implemented with scoped evidence (2026-12-05).** Depends on [GI1](GI1.md).
See the [implementation journal](../../../../.spec/journal/2026-12-05-render-gi2.md).
The 8-ray tier exceeds the proposed GI3 cost budget; general quality acceptance
and temporal stability remain open.

## Trace and source contract

Use `ceil(W/2) × ceil(H/2)` receiver samples. Select an actual valid surface
from each full-resolution 2×2 block (initially nearest positive view depth),
and retain its UV, identity and normal; never average foreground/background
positions. Start with 8 cosine-weighted hemisphere directions per receiver,
64 hierarchy traversal iterations and 8 m maximum trace distance. These are
bounded initial quality defaults, not accepted performance settings. Use a
deterministic sequence; freeze its phase for debugging.

Offset along the geometric/shading-normal policy by a scale-aware bounded
bias, initially `max(0.01 m, 0.001 * view_depth)` capped at 0.05 m. Trace the
projected world ray against min/max intervals, skip empty intervals, refine
overlaps to level 0 and require a finite positive distance and normal/facing
agreement. Initial hit thickness is `max(0.02 m, 0.002 * depth)` capped at
0.10 m; thin-wall tests decide whether it is acceptable. Near-plane crossing,
behind-camera projection, leaving the viewport, distance/step exhaustion and
invalid intervals have distinct outcomes. Bound all loops and division cases.

A validated hit samples GI0's diffuse L0 at the hit UV. It is not a second
receiver-albedo application and never reads SceneHdr after GI composition.
Reject unsupported transparent/back-facing hits. Confirmed background can use
environment; unresolved directions retain unknown confidence and the fallback
policy from [architecture](../PLANS.md#radiometric-and-composition-contract).
Do not divide by successful hits alone or turn every miss into sky.

## Passes and reconstruction

Fragment trace → raw irradiance/confidence → two separable small bilateral
filter passes → joint bilateral full-resolution resolve/composition.
Weights use view depth, world normal, surface identity and receiver-plane
distance; filters do not mix unrelated front/back surfaces. An empty valid
neighborhood returns the existing diffuse fallback. Use RGBA16F transient
irradiance with estimate confidence in alpha and separate bounded trace-result
diagnostics. Known-ray coverage is metadata, not a second energy multiplier.
Screen-space GI's state/algorithm stays with its Render owner, not the frame
orchestrator. No temporal accumulation yet.

## Exit evidence

Show colored-wall bounce in a controlled diffuse fixture and textured Sponza;
provide raw/filtered irradiance, confidence and hit-class views. Check walls,
silhouettes, sky, metallics and GI-off identity on Vulkan/OpenGL. Compare a
small deterministic scene against brute-force screen traversal and a matched
PT reference; screen coverage error is labelled separately from traversal bugs.
No light is invented for off-screen emitters. Record trace/source/filter/
resolve GPU scopes, step counts, hit/unknown fractions and exact memory. Use
bounded asynchronous diagnostic counters if introduced; never read back per
pixel or wait on the GPU each frame. CPU traversal/reference and graph/target
tests precede runtime checks. Temporal noise is expected at this stage.

## Implemented boundary and evidence

Opt in with `pipeline/gi2.renderpipeline`; ordinary roots keep SSGI disabled.
The feature fragment owns trace → filter X → filter Y → full-resolution resolve,
then reuses GI0 composition. Defaults are 8 rays, 64 iterations and 8 m. Sparse
Hi-Z levels 0/2/4/6 keep ten sampled inputs; missing levels bind level 0.
`traversal=1` selects bounded exhaustive L0 marching for diagnostics.

Raw half-resolution MRT attachments store E/confidence, receiver selection /
known-hit fraction / normalized mean iterations / dominant outcome, and four
unknown-fraction groups. Outcomes distinguish hit, viewport exit, near plane,
distance limit, step limit, empty screen, backface and invalid ray. Capture
`ssgi_raw`, `ssgi_filtered`, `ssgi_coverage`, `ssgi_steps`, `ssgi_hit_class` and
`ssgi_unknown`; `diffuse_irradiance` shows the full-resolution result. Unknown
groups are exit, near/invalid, distance/empty, and steps/backface; the RGB capture
shows the first three, with the fourth inferred alongside hit coverage.

Cornell GI-off matches GI1 byte-for-byte on Vulkan and OpenGL. A bounded
210×112, one-ray, 256-iteration OpenGL comparison produces identical raw E and
coverage for hierarchy and L0 traversal without exhausting either loop. CPU
slab enumeration independently checks odd, one-dimensional, perspective,
orthographic, empty/backface and thin-edge cases. Cornell, the emissive bounce /
metal fixture, sky, textured Sponza and Sponza-259 have scoped runtime evidence.

Three optimized Vulkan Sponza pairs at 1920×1080, each with 120 warm-up and
300 distinct GPU frames per mode, measure graph GPU p95 4.54–4.95 ms for GI1
versus 11.89–12.74 ms for GI2. These are total graph-scope results, not a claim
that the proposed ≤3 ms incremental GI3 budget passes. GI2 target payload is
37,324,800 bytes (35.596 MiB), excluding GI0/Hi-Z, pool padding and retained
generations. No GI history is allocated.

The user keeps PT disabled. The retained September Cornell PT capture is a
qualified visual reference; current raster uses a one-sided center approximation
for the rectangle and hard shadow maps. No new matched PT error result, thin-wall
dark-side leakage bound, moving-scene temporal acceptance or off-screen recovery
is claimed. GI3 addresses temporal reuse; GI5 adds independent world refresh.
