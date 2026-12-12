# Hybrid moving TAA

Goal: reduce shimmer on moving subpixel conveyor slats while preserving resolved edge contrast. Use the approved conveyor camera and GI5 pipeline.

## Plan and TODO

- [x] Inspect `TemporalAaPass`, its stationary accumulation, the resolve shader, and native ID/reference diagnostics. The current moving path falls straight back to one current reconstruction when the nearest history identity changes. A one-frame camera hold also gives the current frame 50% weight after a move.
- [x] Extend the existing resolve shader. Use motion, local luminance curvature and reprojected history to select and weight local spatial AA. Keep history validity checks on ID, normal and depth, and persist motion information through the existing color history alpha. Keep this policy local to Render's TAA resolve.
- [x] Verify shader compilation and run native Debug Vulkan on the conveyor level. Compare moving RMS, gradient RMS and reference edge gain with the frozen same-pose pilot, including all 24 IDs. Seek lower error and preserved detail on the selected fine conveyor (edge gain at least 0.8). Check the normal textured Sponza path.
- [x] Record measurements, limits and any remaining regressions.

[Implementation and measurements](../journal/2026-12-12-hybrid-moving-taa.md)
