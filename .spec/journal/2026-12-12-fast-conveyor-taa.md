# Fast conveyor camera motion

## Near detail and recovery

The [R7.3 strategy](../../docs/render/.plan/R7.3-taa-local-aa.md) calls for
per-deck contrast and error checks. A passing row mean hid two soft conveyors.
Inspected the G-buffer motion convention, TemporalAaPass, the stationary
counter, SampleMovingLayers and the distance replay. Keep the coverage estimate
and short hold inside the existing resolve. The stationary counter owns
submitted scene stability and cannot classify a pixel. No new buffers,
descriptors, draw calls or lifetime changes.

Check opposite boundaries independently up to two pixels during approach.
Use jitter-relative distance weights within each radiance layer as the
surface grows. The eight visibility samples still determine the fraction
of each layer. Store near growth in the 64 band of the existing RGBA16F alpha.
On stopping, cap the extra motion hold at 0.75 on growing surfaces, preserving
the normal progressive weight and longer hold for unresolved facets.

The existing PID and desktop check in cg0_runtime.window can now send the
GLFW30 window to the bottom without activation. Only the distance replay
opts in. MCP handles launch, status and inspection. The repository collector
uses local JSON-lines IPC because MCP lacks timed pose and readback batches.
The replay now reports gradient RMS error and individual gains alongside
filtered band RMS. Use conveyor_distance.py with --view approach
--checkpoints-only or --view both, then --compare on matched JSON manifests.

The asymmetric test alone left a weak fine deck. Weighting facets and
shortening all holds increased distant band error. Shortening only holds
without alternating faces still increased lateral overview fluctuation from
0.880 to 0.997. A flag confined to pixels traced by the visibility path left
adjacent gaps with a different recovery rate. One repeat had 0.73 fine-deck
gain. These were exploratory variants, with no performance claims.

### Matched background replay

Dirty 40ebf37c with unrelated changes present. Same previously built
RelWithDebInfo executable throughout this quality comparison. Vulkan validation
off, 1533×857 at 58°, fully resident GI5 mode 3, ray-query shadows and TAA on,
PT off. Start each checkpoint after 64 settled samples. Compare to the frozen
taa-bg-control reference in save/diagnostics/conveyor-distance. The control
uses the 9d852f48 shader with normalized line endings (a7d09b57). The candidate
is 47e30bc5. Six camera steps took 32–35 rendered frames. These captures
test moving poses with short holds and different jitter phases. They cannot
establish consecutive-frame shimmer or a fixed-cadence improvement.

| Run | Mean band RMS | Arrival RMS | Front gains | Front gradient RMS | First stop sample |
| --- | ---: | ---: | --- | ---: | --- |
| taa-bg-control | 1.402 | 2.188 | 0.771, 0.955, 1.063, 0.872 | 6.48 | 1.29 at +8 |
| taa-near5 | 1.370 | 1.893 | 0.725, 0.988, 1.041, 0.844 | 7.26 | 1.08 at +7 |
| taa-near5-repeat | 1.368 | 1.909 | 0.917, 1.038, 1.058, 0.983 | 5.67 | 1.28 at +7 |

The finest deck still fails at −0.475 px vertical jitter and passes at
+0.364 px. Gradient error also regressed in the first run. The replay
requested background placement in all three runs. Two samples in taa-near5
recorded foreground focus at completion. The control and repeat stayed
unfocused at all five checkpoints.

For the 32-capture lateral paths, taa-bg-side-control vs taa-near5-side,
overview fluctuation changed from 0.880 to 0.856 and far from 0.361 to
0.374. Overview near gain was 0.826 vs 0.830. These are single sweeps.
Far fluctuation remains a risk. Keep the fixed-cadence, per-deck, zoom,
independent-motion and disocclusion gates open.

### Timing and checks

After both builds finished, taa-near5-cost sampled 80 distinct moving
GPU frames on the RTX 4070 Laptop. Same RelWithDebInfo Vulkan GI5 setup,
58° approach, ray queries on, PT off, 1533×857, complete residency and
graph timings, 64 settled plus 120 warm frames, 12 updates discarded,
no captures or concurrent tests. Median / p95 for the entire TAA resolve
was 0.215 / 0.475 ms and for the GPU frame 5.733 / 8.996 ms.
This diagnostic uses the previously rebuilt approach executable with the
new shader. It excludes unrelated in-progress C++ edits.

The f23efaf5 control compiled out the two ray-query blocks in main while
retaining the same variant, shared acceleration structure and basic TAA.
The first control (taa-near5-off-cost) had a 111.899 ms median GPU frame
and seven TAA samples over 1 ms. Exclude it from the cost estimate.
The repeat (taa-near5-off-cost-b) measured 0.099 / 0.156 ms TAA and
5.119 / 8.547 ms GPU frame. The first candidate minus this control gives
+0.115 / +0.320 ms on the respective TAA percentiles. The p95 difference
exceeds the proposed 0.30 ms budget. Restore and verify shader 47e30bc5.

glslangValidator passed for Vulkan 1.2 with ray queries and OpenGL without
them. Debug KimPeanutEngine built. CTest preview and run selected all six
TemporalAaPassTest and TemporalAaStationaryHistoryTest cases, all passed.
Python unittest discovery for conveyor_*metrics_test.py passed 11/11.
Scoped placement and whitespace checks passed.

Debug Vulkan with validation verified the moving endpoint, valid history
and settled hold in taa-near5-debug-30736 at 1533×857. The canonical
Sponza check reached full residency at the same extent with TAA, GI5 mode
3 and ray-query shadows. Captures under save/screenshots/validation are
taa-near5-sponza-base_color.png and taa-near5-sponza-scene_color.png.
Mean absolute RGB changes vs scale-resident-sponza were 3.96 and 3.31
display levels respectively at unmatched jitter. The scene retains textured
fabric, brickwork and lighting. This is a smoke check. No required graph
failure or logged validation error. Existing unused vertex output location
7 warnings remain. OpenGL was compile-checked only.

## Approach correction

Aim to lower matched deck band error at all five approach checkpoints, retain at least 0.8 front-row gradient gain on arrival, and check the previous lateral paths. Inspected G-buffer validity, TAA bindings and resolve, and the reference collector. Use temporary shader instrumentation to distinguish rejected motion, rejected history and filtering. Keep pixel policy in the shader and reuse existing history and frame verification. No new engine resources planned.

Temporary flags showed invalid motion on all five moving frames, with camera history present but object history absent. Inspected SceneDrawRecorder, FrameContext::UpdateStableUniform, SubmittedTransformHistory and ShadowPass. The scalar shadow draw uses the same stable key as the G-buffer and overwrites its mapped bytes with model-only data. Build one consistent payload in the recorder for scalar, shadow and instanced draws. Verify the original G-buffer memory after recording the shadow. Restore both diagnostic shaders unchanged.

### Matched evidence

The original live camera had zoomed to 30°. Its settled silhouette was about 2.06 times wider than the fresh level at 58°, consistent with the ratio of the projection tangents. Restoring 30° reproduced the old settled frames within 0.23 gray levels mean absolute RGB difference at every pose. The earlier 58° grid on that run sampled the wrong locations. The scores in the prior replay section are superseded. The fixture still defaults to 58°. Offline analysis now accepts --approach-fov, retains decks with at least half of the sampled interior in view and records their indices.

Rebuilt the original recording path for a fresh 58° control and the corrected recorder for the final run. All builds use dirty c1a080af. The initial resolve is f335d7d3. With the recorder fix alone, 58° moving band RMS fell from 6.786 to 1.570, but endpoint gain was only 0.518. Giving newly sampled visibility more weight and checking two-pixel spans improved the endpoint. Applying this during all motion raised the lateral overview fluctuation to 1.200. The final resolve 72858391 gates the extra spans on perspective expansion and fades the maximum near history from 0.75 to 0.15 with relative view-depth change from 0.2% to 0.8%. A second layer must be present in the radiance taps. No new allocations, bindings or rays per qualifying pixel. More pixels can qualify. The submitted-transform and frame-buffer owners are unchanged.

RelWithDebInfo Vulkan, validation off, native 1533×857, GI5 effective mode 3, ray-query shadows on, PT off, TAA on, full residency. Used the existing collector via local IPC after MCP launch because MCP lacks batched replay. Each of five checkpoints uses one verified capture after six 0.516 m steps from a 64-frame settled start. Preludes varied from 30 to 35 render frames including gaps. This is a sampled approach and does not establish continuous camera behavior. In save/diagnostics/conveyor-distance compare forward-control58 and scale-final against the former's settled reference. Settled mean absolute RGB difference stayed below 0.12 at each pose. Each deck has a 32×56 sample grid and the band statistic uses 5×5 filtered grayscale.

| Progress | Before RMS | After RMS |
| --- | ---: | ---: |
| 25% | 9.827 | 1.110 |
| 45% | 6.442 | 0.863 |
| 65% | 4.274 | 1.457 |
| 85% | 5.175 | 1.787 |
| 100% | 8.211 | 2.287 |

Mean error decreased 77.9% across 120 deck/pose pairs, 119 improved. Endpoint front gradient RMS error fell from 13.84 to 7.21. Mean gain reached 0.819 with individual values 0.65, 0.89, 0.99 and 0.75. Seven frames later gain was 0.898 and band error was 1.587. Early stationary band error is higher than before. The wider unconditional filter trial's 0.978 gain did not carry over to the final run. Lateral repeats with the expansion gate, prior to excluding orthographic cameras, measured 0.850 overview and 0.356 far compared to 0.808 and 0.394 for the previous distance filter. Near lateral gain was 0.821 vs 0.827. Variable screenshot cadence limits small comparisons.

At the original 30° zoom, forward-verified vs scale-zoom, 20 decks retained at least half their interior at each pose. Corrected RMS by checkpoint was 3.626 → 1.686, 3.581 → 1.752, 3.347 → 1.973, 3.738 → 1.840 and 3.069 → 2.175. Mean RMS fell from 3.472 to 1.885 (45.7%, 89/100 improved). Nearest visible row gain at arrival was 1.036, gradient error fell from 7.09 to 6.19. The first row is largely outside the zoom view. Some bands persist. Near slats can still shimmer and early stationary error is higher in both views. The 30° view was loaded temporarily and the original 58° level file restored byte for byte.

### Approach cost and validation

RTX 4070 Laptop GPU, same dirty c1a080af RelWithDebInfo Vulkan GI5 conditions and 1533×857 viewport as the quality sweep. Rebuilt KimPeanutEngine, validation off. After convergence and 120 warm frames, discarded 12 updates and collected 80 unique GPU frames per run with complete graph timings, valid history and zero stationary samples. Each traversal advances through 80 poses then returns to a settled start. The sampled positions can vary across runs. No concurrent builds or tests. With the corrected recorder, compare scale-cost against scale-control-cost, which compiles out the two local AA blocks while retaining the ray-query variant, shadows and TAA. Restored the final shader and verified its SHA-256. No separate acceleration structure or render target.

| GPU milliseconds | Control median / p95 | Local median / p95 |
| --- | ---: | ---: |
| TAA resolve | 0.126 / 0.145 | 0.254 / 0.360 |
| Total GPU | 5.465 / 6.513 | 5.599 / 6.974 |

The single paired run estimates a 0.129 ms median resolve cost for the combined local paths. Reproduce with tools/validation/r7/conveyor_distance.py --view approach --timing and the MCP-launched runtime PID and a fresh tag. For quality, use --view approach --checkpoints-only and --compare BEFORE.json AFTER.json with --approach-fov 30 for the zoom view. The paired analysis freezes the earlier settled images. The camera must have the indicated actual FOV at capture time.

Built KimPeanutEngine for Debug and RelWithDebInfo via cmake --build build --config CONFIG --target KimPeanutEngine -- /m:1, plus RenderSystemTest for Debug. After CTest preview, all 24 selected tests for scene recording, stable uniforms, submitted transforms, shadows, TAA and reprojection passed, including ShadowRefreshPreservesRecordedScalarMotionAndIdentity. All 11 conveyor Python tests passed. glslangValidator passed for Vulkan 1.2 ray queries and bound OpenGL. OpenGL runtime and independent object motion remain unverified. Scoped placement review and git diff --check passed.

Debug Vulkan validation verified the first moving pose before repeated telemetry misses at the second. Stopped that replay to run Sponza. The command connection closed with the stopped engine, so the full Debug route is unverified. Both RelWithDebInfo sweeps completed all five poses. Fully resident Sponza with GI5 mode 3 and ray queries at 1533×857 produced scale-resident-sponza-{base_color,scene_color}.png in save/screenshots/validation. The textures and lighting were intact, mean absolute RGB differences vs sharp-sponza were 2.76 and 0.52 display levels at unmatched jitter. No Vulkan errors or required graph failures. Pre-existing vertex location 7 warnings remain. Restored the user's camera transform in the 30° RelWithDebInfo runtime on Default.

## Far-to-close replay

Measure motion error against a settled capture at the same point along the approach, check front slat contrast at the endpoint and track recovery after stopping. Inspected the timed desktop motion, distance sweep and reference collectors. Extend the distance tool for the specific path and deck grid, reusing the reference collector's exact frame checks, native screenshot and residency checks. Keep rendering and camera defaults unchanged.

Reused the running RelWithDebInfo Vulkan GI5 mode 3 process, PT off, ray queries and TAA on, shader f335d7d3, dirty c1a080af, resident 1533×857. MCP lacks timed sequences so the replay used the existing local IPC collector. The illustrative 81-position route in save/diagnostics/conveyor-distance/forward-sharp/approach.mp4 includes readback gaps and partially settled images. The more reliable comparison is forward-verified/approach.json from conveyor_distance.py --view approach --checkpoints-only, followed by --analyze-approach. Each of five independent trials warms 64 frames and uses six 0.516 m increments with shortest-angle interpolation from the user's far view to the level camera. Those increments took 33–35 render frames. These are stepped approaches, with one accepted motion sample per checkpoint. No continuous frame-rate or repeatability claim.

The first trials exposed a timing error. Camera state follows frame_number while the graph's stationary counter follows gpu_frame_number. The reference collector now batches telemetry and matches those frames. Frames 20 and 68 in the route used the first frame inferred from a subsequent unsaturated consecutive stationary run, marked stationary_run_end. At steps 36, 52 and 80 the graph directly reported zero stationary samples. All five captured positions matched, TAA was valid and no history reset occurred during each prelude. Earlier same-frame acceptance using an unaligned counter needs rechecking. The previous lateral trajectory comparison uses a different statistic and still reproduces.

Superseded measurements used the wrong zoom. At 25%, 45%, 65%, 85% and 100% of the route the reported band errors were 3.63, 3.73, 2.78, 2.74 and 2.44. Discard these values, the 0.924 gain and the earlier 78% post-stop recovery claim. The moving versus settled images still demonstrate the artifact. See the corrected analysis above.

## Far-camera and sharpness follow-up

Compare the current facet shader with the same GI5 camera pulled 18 m back along its view direction. Require lower broad-band fluctuation on distant decks, higher reference-correlated slat contrast on the original front row and lower reference error. Measure local visibility cost using matched moving GPU timestamps with and without the ray path. Inspected the TAA pass, shader, graph timing collector and native replay helpers. Keep reconstruction local to the existing resolve and reuse the collector's camera, residency and capture checks. Use the same TLAS and history attachments. No extra pass or allocation is needed.

The slow-pilot improvement still leaves visible moiré during fast movement. Reproduce with a 0.24 m final lateral step (40 times the slow pilot), using the same fixed endpoint, GI5, native 960×540 output, and frozen settled reference. Compare two repeats for each of 24 conveyors. Also exercise a continuously moving camera.

Inspected the TAA resolve, motion output, pass settings, and reference replay. At speeds of 1.25 pixels/frame or higher, the resolve skips the neighboring history ID/depth/normal test entirely. The spatial fallback examines only immediate neighbors, which can miss an aliased band spanning multiple pixels. Extend the existing resolve locally. Measure error and edge gain before accepting the change.

## Implementation and results

- [x] Extend the existing camera replay and both metric collectors to cover a 0.24 m final step and six lateral oscillations in six seconds. The continuous trajectory has a 0.8 m amplitude and a nominal peak speed of 5.03 m/s.
- [x] Extend the TAA resolve's history recovery to fast motion. Weight the compatible taps in the reprojected footprint by bilinear coverage and retain the local color bound. Adapt the spatial fallback's radiance weighting on rapidly moving, high-curvature image detail. All inputs and history images already belong to this pass. The change adds shader reads with no new GPU allocation or lifetime.
- [x] Compare against the previous hybrid resolve in Debug/Vulkan at the accepted high camera, GI5 mode 3, path tracing off. At native 960×540, two repeats per version used the same endpoint, frozen settled reference and 59-frame prelude. Mean per-conveyor luminance RMS fell from 0.06117 to 0.05106. The fine conveyor in row 02 lane 01 fell from 0.06759 to 0.04157 with median edge gain 0.999. Nineteen of 24 improved. Five regressed, and four failed the 0.8 edge-gain guard. The front row's median gain fell from 0.666 to 0.637.
- [x] Check continuous motion at 1533×857. Fourteen moving captures per version yielded mean per-conveyor neighbor RMS of 0.02570 before and 0.02031 after. Capture spacing can vary, so this comparison supplements the same-pose reference. Native manifests and metrics live in `save/diagnostics/conveyor-{reference,alias}/fast-{base,after}/`.
- [x] Reject foreground velocity dilation and a wider spatial filter. Dilation raised mean reference RMS to 0.05337. The wider filter reached 0.05073 but improved only 17 conveyors and passed the edge-gain guard on 18. Restored the measured history-tap shader, SHA-256 `8295264790302808d3d8362c66e1d80160beff95d5640c333890489ceb18175a`. Also captured the resident Sponza base color and resolved scene color as a Debug/Vulkan smoke check.
- [ ] Residual diagonal bands are still visible in the conveyor crops. Fast rotation and forward motion remain unmeasured, as does GPU time. Treat the current result as a partial improvement.

## Coherent moving coverage

Goal and TODO for the next iteration

- [x] Reduce same-pose RMS and gradient RMS relative to `fast-after`, checking the front row's detail and continuous replay.
- [x] Test whether a history surface that reappears in the current footprint and moves coherently can support linear coverage accumulation across ID changes.
- [x] Check the normal textured path and document remaining failures.

Inspected the PBR motion output, the TAA pass bindings, jitter, the resolve and both replay collectors. The resolve already owns pixel-level validation and has the required prior metadata and current motion textures. Keep the algorithm there and reuse existing history ownership and submission rules.

The opposite-neighbor trial improved only 9 objects. A 3×3 search improved 21, with mean RMS 0.04311 and gradient RMS 0.02477. Front-row contrast is still weak. The user requested localized AA for persistent moiré.

Epic's [TSR documentation](https://dev.epicgames.com/documentation/en-us/unreal-engine/temporal-super-resolution-in-unreal-engine) describes luminance tracking for repetitive subpixel detail and the ghosting risk of relaxing history rejection. The Godot study in the [static investigation](2026-12-11-conveyor-static-taa.md) covers neighborhood validation. For geometry undersampling here, test new subpixel visibility samples on moving two-layer pixels. Reuse the deferred lighting pass's graph-declared scene TLAS and ray-query variant pattern, with selection and sampling in TemporalAaPass. No additional acceleration structure or full-screen supersampled target. Validate the bound fallback, graph, native captures and contrast before selecting the change.

### Local visibility experiments

The graph now declares a fragment-stage read of the existing scene TLAS when ray-query shadows are active. Each of the seven raster fragments supplies its existing input. The compiled TAA pass binding selects the shader variant. The pass owns the pipeline and frame-local bindings, including the stable camera transform. The graph controls the acceleration structure lifetime and ordering. The bound variant needs only raster buffers.

The eight-ray trial (`motion-ray8`) improved 23/24 moving reference errors and retained contrast on 24/24. Applying the correction after accumulation raised continuous neighbor RMS to 0.02908, so this combination was rejected. A 16-ray tent trial had only one frame-verified repeat and was discarded. The integrated trial (`integrated-repeat`) averaged visibility before accumulation but capped its history at 0.8. It still measured 0.02488. The wider ID validation (`motion-band`) reduced same-pose RMS to 0.04133 and gradient RMS to 0.02335. The continuous runs measured 0.02058–0.02082 with different sample counts and focus.

The final trial uses eight stratified visibility queries only on moving pixels bracketed by a second object and separated in view depth. Shading comes from local HDR samples for those two layers. It also extends the luminance range for clipped, validated history only by contrast visible on both sides. The integrated result is accumulated through the normal TAA history. The shader cannot recover a layer entirely absent from the local raster samples.

For a separate banding diagnostic, project the inner 2 × 4 m of each deck with the fixture's camera and object transforms. Apply a 3×3 box average to the signed linear luminance residual against the frozen settled reference and take RMS within each projected polygon. Average the 24 object scores equally across the two repeats. The reference remains the same for all trials.

### Comparison before handling alternating faces

Dirty tree based on `c1a080af`. Debug Vulkan with validation, GI5 mode 3, ray queries active, PT off. Same high camera at +0.15 m, 0.24 m lateral increments, two captures each with 59 prelude frames and zero stationary samples. The 960×540 matched reference sets use the same frozen images. Jitter phases differ.

| Equal-weight mean over 24 objects | fast-after | motion-stripe |
|---|---:|---:|
| Same-pose RMS | 0.05106 | 0.03875 |
| Gradient RMS | 0.03089 | 0.02198 |
| Deck interior RMS | 0.04568 | 0.03165 |
| Deck interior 3×3 averaged residual RMS | 0.02549 | 0.01615 |

23 objects improved. Row 00 lane 02 regressed 6.7%. 19 objects met the 0.8 edge-gain threshold, down from 20. The near row has softer detail than the reference. See `save/diagnostics/conveyor-reference/motion-stripe/comparison.json` and `save/screenshots/validation/motion-stripe-comparison.png`.

The 1533×857 six-cycle Debug native replay was inconclusive for continuous motion. Neighbor RMS was 0.02031 before (14 moving captures), 0.01791 in `motion-stripe` (7) and 0.02087 in `stripe-warm` (11). Edge-only RMS changed from 0.02114 to 0.02163 and 0.02380. Cadence, foreground focus and the retained pixel set varied. Treat persistent shimmer, fast rotation, independent occlusion and GPU cost as open work.

Built KimPeanutEngine in Debug and RelWithDebInfo. Built RenderGraphTest and RenderSystemTest in Debug. All 15 previewed CTest cases passed with `-R 'TemporalAaPassTest|TemporalAaStationaryHistoryTest|RenderGraphCompatibilityTest|RenderGraphModularTest'`. This includes the conditional TLAS read and dependency against the legacy graph. Sponza Debug Vulkan reached full texture residency with TAA, ray queries, GI mode 3 and no required graph failure. Base color and scene color exported at frames 3229 and 3249. Placement and scoped whitespace checks passed.

### Alternating faces at full resolution

The 1533×857 replay showed broad curves on row 04 even where coverage never switched to the floor. On the same object within 0.5% of predicted view depth, a large normal change can indicate two faces sampling alternately. Use the sign of the existing floating-point speed channel to retain this evidence through short holds. Relax only the luminance bound during these events. Chroma remains bounded. Clear the flag as luminance agrees again or motion stops. Different objects still need the neighborhood validation. This heuristic can retain stale shading at very close same-object disocclusions.

For the full-resolution check, two opposing 0.8 m camera sweeps per cycle are sampled at 30 cosine-spaced positions, repeated for 60 native PNGs. To isolate broad moving curves, box-filter display luma over 5×5 pixels and bilinearly sample a 32×48 grid fixed on the inner 1.9 × 3.7 m of each deck. Report the square root of the mean per-point temporal variance, in 8-bit display levels. Exclude offscreen points. The comparison isolates the final facet change against the previous local-visibility implementation. It is a sampled trajectory with variable readback delays. The primary 960×540 comparison still uses exact moving-frame checks and frozen references.

Final shader `87d24ea124b95210ce6958f07fa005742864e777c8395097b23fb06e73748318` compiled in the native Debug Vulkan run, and glslangValidator passed for Vulkan ray queries and the OpenGL bound variant. The earlier Sponza smoke check predates this shader-only change. Eight Python metric controls passed. The Debug conveyor replay used the existing IPC collector because MCP does not batch camera and capture commands.

- `conveyor-reference/motion-facets` vs `fast-after` with the same 59-frame prelude, camera, repeats and frozen reference reduced RMS from 0.05106 to 0.03679, gradient RMS from 0.03089 to 0.02101, and interior 3×3 residual from 0.02549 to 0.01281. 22/24 objects improved. Row 00 lane 02 and row 01 lane 03 regressed 7.3% and 2.1%. 18/24 passed the contrast threshold, including all of rows 02–05.
- `conveyor-alias/motion-facets` and `facets-warm` gave native neighbor RMS 0.01167 and 0.00973, edge-only RMS 0.01336 and 0.01142. The previous fast baseline measured 0.02031 and 0.02114. These six-sample moving windows had different cadence and focus from the 14-sample baseline. The short settled windows measured 0.00326–0.00337 versus 0.00116 and had fewer frames to converge.
- RelWithDebInfo Vulkan at 1533×857, GI5 mode 3, TAA and ray queries enabled, complete texture residency, 64-sample warm-up. Across all 24 decks the 60-position temporal variation decreased from 1.652 to 1.068 display levels. Row 04 went from 4.264 to 1.352. The clips under `save/diagnostics/conveyor-motion/taa-facets/` play at 15 fps. The top crop in `far-row.mp4` is the earlier eight-query implementation with stripe bounds, the lower crop includes facet tracking. Two desktop recordings lost focus and were excluded. The viewport captures include some residual bands. GPU cost, independent motion, full OpenGL runtime behavior, camera rotation and ghost trails remain unverified.

## Distance-aware moving TAA

The initial 18 m retreat was a pilot. The final far pose uses the user's camera at (1.788793, 50.069, 40.00697), pitch −34.9°, yaw 264.2002°. The overview uses the unchanged level camera. Both use the 24 parallel-slat conveyors in level/taa_conveyor.level.

Adapted the [UE TSR flickering analysis](https://dev.epicgames.com/documentation/en-us/unreal-engine/temporal-super-resolution-in-unreal-engine) idea of monitoring display-range luma and relaxing history rejection for oscillation. Here the existing history alpha packs the sign of the luma deviation alongside speed and the unstable flag. On the hybrid path the projected pixel footprint ramps from 42 to 70 mm. Opposite taps must agree on depth and motion. Repeated visibility changes or unstable history enable local area filtering. Full filter weight skips further visibility queries. At close range the visibility correction limits history and adds a small bounded detail correction. This stays in the TAA resolve with no new render targets, bindings, lifetime or synchronization. Thresholds are empirical and depend on scene scale. Neighboring objects at similar depth and velocity could leak history.

### Sampled quality

Use tools/validation/r7/conveyor_distance.py with --pid and a fresh --tag on the resident MCP-launched GI5 runtime. The tool reuses the existing native collector for timed JSON-lines commands because MCP lacks batched pose and capture replay. For each camera use --compare BEFORE.json AFTER.json on the resulting sweep manifests. Offline analysis requires OpenCV. Under save/diagnostics/conveyor-distance the before manifests are facets-sweep/overview.json and live-baseline/far.json. Both after manifests and the two comparison clips are in filtered-sharp. Earlier shader hash 87d24ea1, accepted shader f335d7d3.

Two cycles of 16 positions with 0.2 m lateral steps between ±0.8 m at native 1533×857, GI5 RelWithDebInfo Vulkan. Project a 32×56 grid on the inner 1.92×3.72 m of each deck. Measure RMS temporal fluctuation of 5×5 averaged 8-bit gray levels per deck and average the 24 values. At four center crossings, project vertical gradients and measure gain and error against the same pre-change settled reference. Frame spacing varies due to readback. Samples use commanded positions and can include stationary accumulation between steps. These are trajectory comparisons, not consecutive-frame or fixed-speed ground truth.

| Measurement | Before | After |
| --- | ---: | ---: |
| Far band RMS | 1.153 | 0.394 |
| Overview band RMS | 0.779 | 0.808 |
| Overview front four gradient gain | 0.788 | 0.827 |
| Overview front four gradient RMS error | 4.525 | 4.153 |
| Far front four gradient gain | 0.582 | 0.352 |

Distant fine detail softens, some bands remain and overall overview fluctuation rises by 3.8%. Rotation, forward travel, independent motion and ghost trails still need coverage.

### GPU cost

Dirty c1a080af, rebuilt KimPeanutEngine RelWithDebInfo, Vulkan validation off, RTX 4070 Laptop GPU. The same cameras, viewport, GI5 effective mode 3, PT off, ray-query shadows active, TAA history valid, full residency. Use --timing with captures disabled. Wait 64 + 120 frames and stationary convergence, discard 12 updates, then collect 80 distinct GPU frame numbers per view with complete graph coverage and zero stationary samples. No simultaneous tests or builds. Compare sharp-gpu with control-gpu, which compiles out both local blocks in main while retaining the ray-query variant, graph and remaining TAA. Each entry is median / p95 in ms.

| Camera | TAA control | TAA local | Median delta | Total GPU control | Total GPU local |
| --- | ---: | ---: | ---: | ---: | ---: |
| Overview | 0.146 / 0.152 | 0.349 / 0.362 | +0.203 | 6.894 / 7.353 | 7.088 / 7.626 |
| Far | 0.085 / 0.094 | 0.117 / 0.122 | +0.032 | 3.241 / 3.923 | 3.279 / 3.656 |

The delta is for local rays, minification filtering and related resolve work together. The comparison excludes the shared TLAS and common TAA cost. It is a single paired run for each view. Restored and verified the accepted hash before Debug validation.

### Validation

Debug Vulkan validation enabled. The far sweep finished 32 captures. Fully resident Sponza at 1533×857 produced sharp-sponza-base_color.png and sharp-sponza-scene_color.png under save/screenshots/validation with TAA, ray queries and GI mode 3. No required graph failure or Vulkan errors. The existing unused location 7 vertex output warnings recurred. The Sponza images show intact textures and lighting, with mean absolute RGB changes of 3.03 and 2.85 display levels from moving-coverage-sponza. This is a smoke check with unmatched jitter.

glslangValidator passed for Vulkan 1.2 ray queries and bound OpenGL. OpenGL runtime remains unverified. CTest Debug preview and run for TemporalAaPassTest|TemporalAaStationaryHistoryTest passed 6/6. Python unittest discovery for conveyor*metrics_test.py passed 8/8. The new --compare command reproduced both summaries. tools/agent/placement.ps1 scoped to shader, TAA pass, distance script and records with FilterMovingBands|SampleMovingLayers|TemporalAaPass::|conveyor_distance passed structural checks. Manual diff review confirmed the algorithm remains local to the resolve. No engine API changes. RelWithDebInfo GI5 restored to the far pose on Default.
