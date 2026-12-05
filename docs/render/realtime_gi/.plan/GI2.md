# GI2 — half-resolution screen-space diffuse GI

**Status: proposed.** Depends on [GI1](GI1.md).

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
irradiance with coverage in alpha and separate bounded trace-result diagnostics.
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
