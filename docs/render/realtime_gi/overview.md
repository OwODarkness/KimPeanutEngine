# Real-time global illumination overview

**Status: GI0–GI5 opt-in implementations with scoped validation, 2026-12-05.** This is a raster diffuse-GI program,
separate from R6 interactive path tracing and RG6 clustered direct lighting.
GI0 supplies transport inputs/composition and GI1 supplies conservative depth
acceleration. GI2 adds bounded half-resolution diffuse screen traces and spatial
reconstruction on Vulkan/OpenGL. GI3 adds separately owned submitted-frame
irradiance history. GI4 adds directional screen probes and filtered irradiance
feedback as an opt-in tier; its quality/cost gates remain open. GI5 adds a fixed,
visibility-aware world irradiance field with independent Vulkan probe tracing;
full acceptance remains open. GI6–GI7 are deferred. Start with the
[architecture](PLANS.md), [roadmap](TODO.md), and [execution spec](../../../.spec/specs/render-realtime-gi.md).

## Goal and scope

Keep raster primary visibility and direct lighting, then estimate diffuse
indirect illumination with fewer traces and spatial/temporal reuse. This trades
accuracy, coverage and response time for bounded work. Full path tracing stays
available for reference images and offline/progressive rendering. Real-time GI
can still use hardware ray tracing: tracing a bounded probe budget is a different
workload from tracing paths for every pixel and bounce.

The first release targets opaque diffuse bounce, camera and rigid-object motion,
and changing punctual lights. Glossy GI/reflections, refraction, participating
media, deformation, and unrestricted multi-bounce transport are later work.
Clustered lighting reduces direct-light candidate work; it does not compute GI.

GI2 is opt-in through `pipeline/gi2.renderpipeline`, with path tracing and
ray-query shadows disabled. Cornell and emissive colored-wall fixtures show
one visible diffuse bounce; unseen lighting still uses the local fallback.
At 8 rays and 64 iterations, three 1080p Vulkan Sponza windows measure graph
GPU p95 11.89–12.74 ms versus 4.54–4.95 ms for GI1. The future GI3 cost and
temporal-quality budgets remain open. See the [GI2 journal](../../../.spec/journal/2026-12-05-render-gi2.md).

GI3's eight-ray temporal tier reduces measured Cornell patch RMS noise by
75.8%, with mean irradiance within 0.5% of the higher-ray screen reference.
At 1080p it adds 0.315–0.376 ms in paired GPU graph p95 comparisons to GI2;
these are differences of window percentiles. Total GI cost and the conservative
131.837 MiB added logical payload exceed the proposed GI3 budgets. Motion,
failure/restoration and separate TAA have scoped checks, while continuous
animated-world quality and timed end-to-end response remain open. See the
[GI3 journal](../../../.spec/journal/2026-12-05-render-gi3.md).

GI4 shares directional traces with per-receiver fallback and reduces measured
Cornell fluctuation, but changes local mean irradiance. Its first guarded
optimized Sponza pair is slower than GI3, and its conservative added texture
payload was about 149.08 MiB at 64 probe directions. The current user-requested
256-direction/16-fallback-ray quality setting further reduces local wall/floor
fluctuation by 61.2% / 43.0%, with about 184.94 MiB added logical payload.
It is not the default or an accepted performance
optimization. Vulkan Cornell now supports finite-area ray-query shadows with
PT off; OpenGL's center-map fallback is not the same reference. See the
[GI4 journal](../../../.spec/journal/2026-12-05-render-gi4.md).

## Assessment of the supplied sequence

GI5 is opt-in through `pipeline/gi5.renderpipeline` or the controlled
`pipeline/gi5_cornell.renderpipeline`. It shares the scene/AS/material decoder,
traces up to 512 probes ×128 directions per accepted frame, and fills unknown
screen transport from directional irradiance/distance atlases. Off-screen red
bounce responds to a light moved out of range and restored at a fixed camera;
camera motion retains the field. OpenGL reports the screen-probe fallback.
This is a DDGI-style diffuse field combined with screen probes, broadly similar
to a small part of Lumen's hybrid strategy, without its surface cache,
reflections or multi-bounce system. See the
[GI5 journal](../../../.spec/journal/2026-12-05-render-gi5.md) for evidence,
memory costs and remaining quality/response/lifetime gates.

The user's seven-stage diagram is a useful progression. Add an input/composition
contract before Hi-Z, and bring the smallest independent BVH tracer into Stage 5.
Otherwise a world-space cache can remember visible results but cannot refresh
unseen lighting. Screen probes, a world irradiance field, and a surface-radiance
cache are different representations; one does not automatically supply the others.

| Stage | Deliverable | What it adds | Limitation / dependency |
| --- | --- | --- | --- |
| [GI0](.plan/GI0.md) | Inputs, composition and measurement | Diffuse-only source radiance, motion/depth contract, off baseline | Required before tracing; current HDR mixes direct, ambient and specular |
| [GI1](.plan/GI1.md) | Hierarchical Z | Conservative linear-depth min/max hierarchy | Acceleration data only; produces no indirect light |
| [GI2](.plan/GI2.md) | Half-resolution SSGI | First visible diffuse bounce and bilateral reconstruction | Screen coverage only; retain explicit unknown/miss confidence |
| [GI3](.plan/GI3.md) | Temporal reprojection | Reuse valid submitted-frame irradiance estimates | Reject disocclusion, stale lighting and invalid motion |
| [GI4](.plan/GI4.md) | Screen Probe Gather | Share directional samples among nearby receivers | Screen-placed probes are still camera-dependent |
| [GI5](.plan/GI5.md) | World-space irradiance field | Persistent visibility-aware probes and independent refresh | Includes minimal Vulkan BVH tracing and hit lighting; screen-only mode remains partial |
| GI6, later | Broader fallback tracing | Optional SDF/software path, screen-miss routing and wider coverage | Requires its own representation/asset/lifetime design; not needed for first Vulkan GI5 |
| GI7, later | Multi-bounce radiance updates | Feed previous indirect transport into hit lighting | Needs convergence, energy, visibility and stale-data controls; not enabled in GI0–GI5 |

The progression is educational and incremental, not a claim that all seven
stages are necessary for every GI algorithm. A DDGI-first alternative could skip
SSGI, but would delay a portable first result and make RT hit shading the first
major risk. The chosen route gets visible, measurable GI earlier and preserves
an OpenGL screen-space tier. [Reference study](references.md)
records the external patterns and local adaptations.

## Intended frame flow

```mermaid
flowchart LR
    G[G-buffer and motion] --> Z[Hi-Z]
    G --> D[Direct lighting and diffuse source L0]
    Z --> S[Screen traces / screen probe gather]
    D --> S
    A[Existing RT scene] --> W[Budgeted world probe trace and blend]
    M[Materials / lights / environment] --> W
    W --> C[World irradiance query]
    S --> R[Resolve and temporal rejection]
    C --> R
    R --> H[Diffuse composition]
    D --> H
    H --> F[Height fog → TAA → tone map]
```

World probes update from their own single-bounce ray results. They do not ingest
the final screen GI or the final SceneHdr in this release. Screen and world
estimates resolve the same irradiance domain and blend by confidence; they are
not added together as two independent lights.

## Completion and performance meaning

First aim for a useful SSGI tier at GI3, then a world-stable Vulkan tier at GI5.
Targets at 1920×1080 on the established RTX 4070 Laptop baseline are **≤3 ms GI
GPU p95 through GI3**, **≤5 ms through GI5**, and **≤16.67 ms total frame p95**
for the selected 60 Hz quality tier. These are proposed budgets, not results or
hardware-independent promises. Report a failed target instead of silently
changing resolution, light count, RT mode, or update rate.

GI5 acceptance includes off-screen light response, thin-wall leakage tests,
probe coverage/age, motion stability, resource retirement, and paired optimized
measurements. Merely displaying cached color or beating PT's timing is
insufficient. See [validation and budgets](PLANS.md#validation-and-budgets).
