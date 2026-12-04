# RG6 — Clustered Local Lighting

- Status: implemented CPU/storage/shader slice; scoped correctness/performance verified (2026-12-04); full exit open.
- Execution: [spec](../../../../.spec/specs/render-graph-rg6.md),
  [journal](../../../../.spec/journal/2026-12-04-render-graph-rg6.md).
- Parent: [overview](../overview.md), [roadmap](../TODO.md).
- Dependencies: RG1 buffer/hazard contracts and RG2 evidence. RG3/RG4 expose
  grid/path selection as validated data. GPU generation is a gated later slice.
- Reference: [Filament source study](../references.md).

## Problem and owner

The raster deferred shader loops over a fixed frame block of at most 64 lights.
Clustering limits the local lights tested per shading point. It optimizes
lighting work, independently of RG5 draw-call batching. It does not reduce
shadow-map render cost automatically and is not a PT light-sampling strategy.

Render lighting owns cluster geometry, assignment policy, ABI and diagnostics.
Reuse LightWorld/LightGpuData and DeferredLightingPass. A focused lighting owner
holds cluster state if its frame/camera lifetime warrants one. Graphics owns
buffers, descriptors, compute pipelines/commands and retirement. No cluster math
or scene light policy belongs in a Vulkan backend.

## RG6.1 — Establish the correct reference and capacity

1. Freeze current finite point range and spot cone behavior, layer masks,
   enabled state and directional/shadow/environment semantics.
2. Record the existing 64-light clamp. For the first parity workload use the
   same admitted light set. For many-light scaling, introduce versioned dynamic
   light storage and a brute-force reference over that same expanded set.
   Never compare against silently truncated legacy output.
3. Measure CPU packing and GPU lighting separately with fixed 0/1/16/64 and
   larger supported light sets. Define total light/cluster memory budgets and
   output thresholds before choosing production grid/defaults.

## RG6.2 — Implement a CPU assignment oracle

Partition the view frustum into screen tiles and depth slices. Begin with all
depth slices, not depth-buffer-dependent occupancy, so assignment has no hidden
G-buffer prerequisite. Use linear positive view depth for cluster indexing;
depth convention conversion is explicit. Logarithmic perspective slices require
positive finite bounds; orthographic projection uses a documented linear rule.

Compute conservative point-sphere/spot-volume intersection with cluster volumes.
A conservative sphere bound for spotlights is acceptable initially if it never
excludes a contributing sample; shader cone tests retain exact attenuation.
Keep directional lights in a separate global list. Unknown/nonfinite lights fail
validation or use an explicit conservative path.

Handle near-plane crossing, camera inside a light, far-range limits, viewport
edges, jitter, resize, projection changes and API clip-depth conventions.
Fragments beyond the clustered depth domain use a correct full-local-list path.
Transparent consumers cannot reuse opaque-depth-pruned lists without proof.

Define versioned outputs: cluster parameters, grid headers (offset/count), local
light indices, global directional indices, light records and overflow diagnostics.
Use stable source identities and deterministic packing for reproducibility.

## RG6.3 — Add scalable storage and shader consumption

The current common ResourceBinding variant does not provide a general storage-
buffer binding. Add only the required typed read/storage ranges and capability
limits, validation, binding lifetime and both backend implementations. Validate
Graphics shader descriptors and Resource shader processing together. CPU-generated
lists still need an actual GPU binding/upload contract; CPU generation does not
make this dependency disappear.

Upload CPU lists through existing frame/buffer owners and expose graph-visible
readiness/uses. Lighting reconstructs the same view position, indexes a cluster
and evaluates its local lights plus global lights. Retain shadow resolution,
material BRDF, SSAO and environment behavior. Preserve a selectable brute-force
path with identical light capacity for validation and fallback.

## RG6.4 — Make overflow correct and observable

Bound counts, offsets, arithmetic and total storage. If allocation or a cluster
list exceeds capacity, grow within budget before publication or mark that cluster
to evaluate the complete admitted local-light list. Whole-frame fallback is also
valid. Never discard contributing lights to satisfy a fixed list length.
Report overflowed clusters, fallback fragments/frames, max/mean/p95 list lengths,
assignment/upload time, lighting GPU time and total bytes.

## RG6.5 — Add GPU assignment only when justified

Use CPU oracle and measured assignment cost to decide. A GPU path requires a
common compute pipeline, DispatchCompute, storage reads/writes, usage/stage
validation, buffer clearing, counts/prefix-sum/index allocation and failure
retirement. A dispatch entry alone is insufficient. Use one existing graphics
queue first; async compute is a separate measured extension.

Declare build inputs and output buffers in the graph, then order lighting reads
after writes. Validate same-usage storage hazards. Capability-incomplete devices
retain CPU assignment or brute force with the effective path visible in stats.
Compare GPU output sets with the CPU oracle before performance acceptance.

## Validation and exit

CPU tests compare cluster candidate sets against exhaustive contribution tests
at deterministic sampled positions and boundary fixtures: no false negatives.
Test camera/light motion, jitter, orthographic projection, depth mapping, layers,
zero lights, maximal overlap, out-of-domain shading and forced overflow.

Debug Vulkan/OpenGL captures compare clustered and brute-force images for the
same admitted lights. Use existing Sponza plus a many-light fixture and freeze
numeric error tolerances; inspect spatial differences and shadow/material parity.
Exercise buffer-allocation failure, resize, reload, pipeline rejection and close.

RelWithDebInfo compares CPU assignment/upload plus lighting GPU and total frame
cost. Show clustered benefit on a many-light workload and correct low-light
fallback/cost. Keep PT workload separate. Performance is workload-specific.

- [x] Cluster lists conservatively cover every contributing admitted local light.
- [x] Scalable storage and brute-force reference share the same light set.
- [x] Overflow/failure paths preserve correctness and report effective behavior.
- [ ] Both APIs pass image/lifetime checks; supported workload benefit is measured.

Risks: light-capacity ABI migration, projection mismatches, list growth, and
assignment cost exceeding saved shading work. Grid sizes are parameters, not
universal optimization constants.

## Implemented first-slice contract

`Render/light/ClusteredLighting` prepares conservative view-cell AABBs and CPU
local-light lists. A spot uses its finite range sphere; exact cone attenuation
remains in the existing lighting shader. Directionals use a separate global list.
Perspective slices are logarithmic, orthographic slices linear. Partition and
lookup use the unjittered camera; jittered world reconstruction still selects
correct candidates, with full-list fallback outside the domain. Exact unchanged
camera/settings/light inputs reuse the CPU artifact; motion and policy changes
invalidate it. Assignment/upload timings and cache reuse are graph metrics.

The shared version-2 storage ABI has a 192-byte header, 1,024 fixed 96-byte light
records, then packed global indices, offset/count pairs and local indices. The
bounded expanded admission limit is explicit in Runtime metrics; both paths
receive that same set. Legacy 64-light ABI remains available to other consumers.
Default grid parameters are tile_size=64, depth_slices=16, max_lights=128 and
index_budget=1,048,576. At most 32,768 cells are accepted. Overfull cells use a
sentinel selecting the full admitted list. Disabled/invalid grids and <=8 enabled
local lights use whole-frame brute force with the same storage ABI. Buffer
allocation failure retries the minimal full-list payload; failure of that upload
rejects required recording rather than presenting partial lighting.

Common Graphics adds read-only StorageBufferBinding and BufferRole::Storage;
Vulkan/OpenGL retain native allocation, range/alignment checks and descriptor
translation. Existing FrameContext owns upload handles, recycling after its slot
fence. The general Vulkan buffer owner also supplies native per-frame slots; this
first implementation therefore reserves up to frames_in_flight squared copies
across logical FrameContexts. It is bounded and reported separately from payload
bytes; later consolidation requires measured memory pressure. Retained buffers
are shared by renderer generations through existing frame ownership. They are
CPU-uploaded retained external reads of the lighting pass, not compute outputs.
A future GPU builder must add explicit graph writes/reads and synchronization.

The public `raster/lighting` fragment exposes clustered_lighting, cluster_tile_size,
cluster_depth_slices, cluster_max_lights and cluster_index_budget. Parameters use
RG4 transactions and recording-only impact. PT light sampling remains independent.

## Scoped evidence and remaining gates

The primary fixture is `level/rg6_sponza_lights.level`: original textured Sponza
objects/camera/sun/environment are unchanged, with 192 point and 64 spot sources
added through the hall. Runtime admits 259 lights. The tile wall remains a small
supplemental fixture. Vulkan/OpenGL deterministic images match brute force exactly.
Debug Vulkan validates the expanded fixture including hybrid ray-query shadows;
optimized Vulkan also completes that mode. Performance comparisons use raster
with RT off and rebuilt RelWithDebInfo, not Debug timings.

Three paired fixed-camera windows (36 distinct latest-frame snapshots per mode)
show lighting GPU p50 2.264 -> 0.813 ms. Per-pair reductions span 47--76%; total
frame pacing/variance prevents claiming an uncapped FPS gain. CPU first-record
assignment is 1.47--3.12 ms, while exact-input reuse is about 0.005 ms. Shared grid
corners/depth boundaries and depth-slice candidate filters bound repeated work.

GPU assignment remains a measured later slice. Moving-camera/light performance,
full-capacity/grid stress and normal window-close evidence remain open. Current
frame-slot, resize and GPU-transaction retirement evidence is scoped; MCP stop is
not orderly-close evidence. Full RG8 acceptance is not implied.

For live experiments, describe root `scene3d.renderpipeline`, component
`raster/lighting`, then validate an instance override such as
`{"raster/lighting":{"clustered_lighting":false}}` with its described base
revision. Use the [activation workflow](../activation.md) to publish or rollback.
Both on/off trials must use the same admitted lights and rendering conditions.
