# CG7 — Optional Conservative Hi-Z Occlusion

- Status: deferred extension; not required for core CG0-CG6 completion.
- Dependencies: accepted [CG6](CG6.md); source Hi-Z contract inspected again.
- Owners: existing hierarchical-depth pass plus focused cluster visibility policy.
- Exit status: [roadmap](../TODO.md).

## Concrete outcome

Reject provably hidden selected clusters without holes during camera/object
motion. Keep the LOD cut independent of the occlusion decision. Start from the
accepted cut and add an optional visibility filter; do not use occlusion to
silently change replacement thresholds.

## Reuse limit

The existing GI hierarchy stores min/max of valid positive linear-depth samples
and skips invalid children during reduction. A valid coarse interval therefore
does **not** mean every pixel in its footprint is occluded. Sky holes can remain.
CG7 must add full-coverage semantics, or treat uncovered samples as non-occluding,
before reusing that hierarchy as an occlusion proof. Existing GI reduction
semantics must not be changed accidentally to suit this new consumer.

## Plan

1. Define an occlusion hierarchy view with farthest depth and full-coverage
   information. A footprint is occluding only if all relevant base samples are
   covered; reduction preserves uncovered state. At viewport edges distinguish
   nonexistent children from uncovered real pixels. Reuse the depth owner's
   dimensions/resource lifecycle; add a dedicated coverage artifact only if needed.
2. Project conservative cluster bounds into the matching view. Round footprints
   outward; test every covered hierarchy cell needed for the footprint, using
   positive linear-depth convention and conservative nearest-cluster depth.
   Near-plane intersections, invalid projection, uncovered/unknown cells, or
   uncertain bias remain visible. Never test only the center sample.
3. Use two-phase rendering: phase A uses prior submitted hierarchy only as a
   prediction; retain rejected selected clusters. Rasterize admitted phase-A
   geometry, build a current-frame full-coverage hierarchy, retest rejected work
   with current matrices, and rasterize recoveries before shading. Preserve
   G-buffer/depth load semantics and merge metrics without double draws.
4. Camera cuts, extent/projection changes, scene/product revision, invalid
   history and rejected submissions disable prediction until valid history
   exists. Current-frame recovery still operates. Apply transform changes in
   current-space bounds; previous occlusion is never accepted as final truth.
5. Test wall holes/sky, thin slits, partially covered tiles, odd extents,
   foreground motion, teleports, disocclusion, near-plane crossings and rapid
   threshold changes against occlusion disabled. Include GL depth orientation
   contracts if hierarchy changes affect that backend's existing GI behavior.

## TODO and acceptance

- [ ] Prove coverage semantics and conservative footprint/depth tests on CPU.
- [ ] Implement graph resources/dependencies and two-phase G-buffer recording.
- [ ] Implement rejected-work recovery and submitted-history invalidation.
- [ ] Add coverage/edge/motion/consumer regressions and GPU fixture comparisons.
- [ ] Show no missing visible surfaces against occlusion-off in Debug Vulkan.
- [ ] Measure rebuilt RelWithDebInfo total cost including both raster phases,
  hierarchy builds, queue storage and recovery; accept only a measured benefit
  on the frozen occluded dense scene with no material small-scene regression.
- [ ] Record extension-specific budgets/evidence and update roadmap separately.

No performance claim is made for this extension yet. It does not require
streaming, software rasterization, visibility-buffer shading, or mesh shaders.
