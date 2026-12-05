# GI1 — conservative hierarchical depth

**Status: implemented; scoped correctness and static 1080p GPU budget verified
(2026-12-05).** Depends on [GI0](GI0.md).
[Execution evidence](../../../../.spec/journal/2026-12-05-render-gi1.md).

## Algorithm and representation

Use positive linear view depth, not raw hardware depth. Each texel stores the
minimum and maximum valid surface depth over its footprint in RG32F. Empty
footprints use an explicit invalid interval (`min > max`), not a fake far wall.
Level 0 reconstructs the G-buffer depth with the active camera convention;
successive levels reduce valid children, rounding footprint bounds outward.
Reject NaNs and nonpositive depths. Intervals accelerate empty-space rejection;
they do not encode all hidden surfaces or wall thickness.

Create separate 2D targets per level, with `ceil(previous_dimension/2)` until
1×1. This avoids adding general mip/subresource writes. A fragment reduction
reads the preceding target and writes the next. For odd extents include every
existing child exactly once, and clamp only to existing children. A graph edge
orders every level. Use integer texel fetch/nearest sampling, no bilinear depth
averaging. GI2's trace contract determines conservative overlap and refinement.

## Placement and API work

A focused Render hierarchy owner describes dimensions and reduction passes;
the graph allocates transient levels and Graphics owns native objects.
Rebuild the level descriptions only when extent/camera-format policy changes.
Add RG32F as a complete format contract: append the enum, byte-size/footprint,
Vulkan/OpenGL color/sample mappings, capability/target validation, shader output
compatibility, and external pipeline parser/inspection support. Native support
must be checked; a missing format reports unsupported GI rather than dropping
to FP16 linear depth. No compute dispatch is introduced.

## Bounds and acceptance

At 1920×1080 the geometric upper estimate including full-resolution level 0 is
`4/3 * W*H * 8`, about 21.1 MiB; use the exact odd-rounded sum for admission.
Start with maximum 4096×4096 viewport and bounded level count; reject larger
requests before allocation. Proposed hierarchy GPU budget: ≤0.5 ms p95 at 1080p,
included in the total GI budget, never counted as free infrastructure.

Compare reductions against CPU min/max for odd/1×N/N×1 extents, all-sky,
near/far planes, slopes, thin geometry and orthographic projection. Verify
Vulkan/OpenGL depth orientation/numeric agreement and input sampling validity.
Test graph producer ordering, resize, allocation rejection and retirement;
capture min/max/validity visualizations on textured Sponza. Select affected Math,
Graphics formats/targets, pipeline compiler and hierarchy tests before CTest.

## Implemented contract

`HierarchicalDepth` owns interval/extent policy; `HierarchicalDepthPass` owns the
fragment pipeline and nearest sampler. The GI1 root declares up to 13 separate
graph targets using bounded `extent_shift`; actual frame extent enables only
levels through 1×1 and invalidates cached plans on resize. Reduction footprints
anchor at the displayed top-left on both APIs, including odd OpenGL rows.
The default root exposes level 0 through `hiz_min`, `hiz_max`, `hiz_validity`;
its diagnostics input can bind a later level for inspection. Depth PNGs are
normalized by the camera far plane; empty validity is black.

229 unique scoped tests passed. Both APIs match at levels 0/4 on controlled and
Sponza captures; perspective/orthographic/sky and resize checks passed. Static
optimized Vulkan 1080p combined hierarchy p95 was 0.095232 ms across 120 distinct
completed GPU frames. These are scoped results, not raw-float GPU readback or
moving-scene/full-stress acceptance. GI2 still supplies tracing and thickness.
