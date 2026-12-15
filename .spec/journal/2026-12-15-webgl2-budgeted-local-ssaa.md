# Many Conveyor budgeted local supersampling

[Technical design](../../docs/render/.plan/R7.3-webgl2-budgeted-ssaa.md)

## Scope and data flow

The browser comparison pilot gates eligible decks by native G-buffer ID
coverage and measures slat pitch perpendicular to the projected slat edge.
It ranks the eligible decks using the first half of the TAA baseline sweep,
packs up to two tight regions and enforces 320,000 extra raster positions per
frame. Pitch selects 4×4 or 8×8 coverage. The scheduler can lower the rate to
stay within budget. The ranked run selected 4×4 in its two crop slots.

The pilot reuses the browser's opaque G-buffer and deferred lighting shaders
with the current frame's materials, lighting and shadows. A 64-pixel tile
histogram counts exact IDs and reduces them to 24 floats. The PBO transfers
96 bytes every fourth submitted frame. Reusable crop targets, local coverage
and the native ID govern the linear HDR samples fed into the normal TAA
resolve. Capture-only instrumentation lives in `build-web/budget-ranked-aa-pilot.js`.
The isolated browser binary publishes the scene projection from Render.

## Browser evidence

- RTX 4070 Laptop GPU, Chrome WebGL 2 through ANGLE D3D11, optimized WASM,
  889×600 scene viewport, authored raster lighting and shadows. Timed 96
  matched approach/retreat frames with capture disabled. The browser reported
  no WebGL errors or disjoint queries. The two crops processed up to four
  decks. The median active-frame raster budget was 229,776 positions and the
  peak was 282,992. The original two fixed crops processed 512,000 positions
  on the matched 4×4 plus 8×8 window.
- Whole-frame GPU elapsed median/p95 was 2.95/5.00 ms for TAA only and
  2.98/7.01 ms for the ranked pilot. Local replay was 0.62/0.86 ms over 94
  active frames. TAA resolve was 0.176/0.183 ms for the baseline and
  0.178/0.193 ms with local samples. GPU ID reduction was 0.32/0.65 ms on
  its 24 sampled frames. Per-pass and whole-frame timers used separate runs.
- On the second half of the lateral sweep, motion-compensated luma delta RMS
  fell from 4.824 to 2.442 across the visible interiors of all 12 decks in
  rows 3–5. The scheduler sampled up to four decks per frame. The score uses a 5×5
  image-space box filter before reprojecting the deck interior. The near
  decks measured 1.630 → 1.797 even though the selection excludes them in
  that replay. The pilot still needs a near-detail and history review.
- Quality validation used the second half of the same scripted lateral route.
  The ranking weights have no independent scene or camera-path validation.
  Production graph integration and whole-level stability remain open.

The local capture runner and raw timing data were generated in `build-web/`.
Timing used scripted frame indices 280–375. The quality replay sampled frames
75–135 of the 30 FPS video, from the second half of the 1.2 m lateral sweep.
