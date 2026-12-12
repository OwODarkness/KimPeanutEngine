# Dense local lighting pilot · 2026-12-12

[Acceptance](../specs/render-many-lights.md) · [Plan](../../docs/render/.plan/many-lights.md)

## Scope and ownership

The question is whether a bounded number of local BRDF and visibility
evaluations can reduce the Candle Dungeon lighting cost while preserving
the original admitted records and converging to their direct lighting.
Keep the original graph selectable, preserve sparse and invalid-grid
behavior, test linear energy and report final-image quality separately.

- Inspected the light record builder, clustered assignment and deferred
  pass. Keep the 1,024-record admission and shadow bindings unchanged.
  ClusteredLighting owns the cached primary and sampling domain. It can
  reuse the conservative cell intersections and complete slice lists.
  Disabled and sparse requests still upload v2.
- Inspected GI preparation, the built-in asset catalog, graph instances
  and the deferred fragment. The existing asset preparation path supplies
  both variants of one new program. DeferredLightingPass lazily creates
  and releases its two optional pipelines in the normal cleanup path.
  Reuse FrameContext storage, the lighting constants, the existing shader
  loop and graph access declarations. No new RHI binding, temporal image,
  additional graph pass, external library or persistent reservoir.
- Sampling applies only to Vulkan opaque deferred lighting. Directionals
  and rectangles remain global. A primary is evaluated exactly. A dense
  cell has two weighted reservoirs with eight draws each. Range, cone,
  luminance and cosine determine the proxy. Primary and miss draws score
  zero. Each retained sample uses the same BRDF and visibility functions
  as the exact loop. The shader advances the phase only on accepted
  sampled frames with TAA. Without TAA it uses a fixed phase.
- The graph reports dense and overflowed dense cells even in exact mode
  for baseline comparison. Candidate and sample metrics describe the
  configured per-pixel budget. They are not hardware ray counters.
  See [profiles and diagnostics](../../mcp/README.md#render-profiles).
  No changes to Aurora GI, transparency, shadow generation or PT.

## Validation

Working tree based on `b614f2e2` with unrelated in-progress editor,
animation, terrain and other changes. All launches used the local MCP
server on the Default desktop. Discovery preceded launch, and live
features and stats were checked again after residency. On some launches
the first ready frame preceded cluster or TLAS activation. Repeating
readiness after warm-up verified the requested profile. Path tracing
stayed off. Debug Vulkan used the Khronos validation layer.

The static fixture is `level/candle_dungeon.level`, camera `crypt_view`
at (0, 1.68, 11.9), pitch 0°, yaw −90°, vertical FOV 59°. The level
contains 1,000 candle points and one global directional light. Reject
comparisons with camera input drift. Use the original RG6 cap of 128 and
a separate exact control with the same 1,024 cap as the sampled root.
Temporary controls change only the root ID and raster parameters.

- Debug build targets were KimPeanutEngine, RenderSystemTest,
  RenderPipelineTest, KimPeanutPipeline and ShaderLabGpuTest.
  After a CTest name preview, 23 targeted cluster, pass, compiler and
  capabilities tests passed. The MCP profile suite passed all ten tests.
  The six GPU tests ran with `KPENGINE_RUN_SHADER_LAB_GPU_TESTS=1`.
  The 9×9 RGBA16F test uses the real shader with 1,000 mixed point and
  spot lights, checks zero contribution, replay, complete overflow and
  three regional means over 256 phases within 2% of exact. It exercises
  the OpenGL shader in isolation. OpenGL scene rendering remains exact.
- At 1275 × 724 with TAA off, exact controls agreed in base color and
  differed by at most one final RGB code. The mode view classified
  922,783 pixels as dense and 317 as background. With a 32-entry cap
  all 2,457 dense cells took the slice route instead of losing lights.

## Image and timing results

The initial proposal used eight uniform strata per reservoir. A fixed-seed
non-TAA capture had mean absolute RGB error 8.66 and p95 36/255. Splitting
16 strata between the two reservoirs and rotating their jitter by a
van der Corput sequence gave 8.12 and 35/255. TAA remains important.
The final Vulkan Debug captures after 100 frames at 1275 × 724 gave
the following absolute RGB errors in 8-bit codes. A ray-query capture
with a visibly shifted camera was discarded and repeated.

| TAA on | Full p95 | Chandelier | Left pier | Gate | Floor | Candles | Full maximum |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Raster | 4 | 5 | 5 | 4 | 1 | 4 | 73 |
| Ray queries | 4 | 5 | 6 | 5 | 1 | 5 | 69 |

The largest differences were at the candle edges around (451,484)
and (705,418). These static final-color checks include temporal jitter.
The unfiltered image shows obvious grain, especially on stone near the
candles. The 256-phase linear unit test passed again with the revised draws.

RelWithDebInfo, Vulkan mailbox with VSync off, no validation layer,
RTX 4070 Laptop GPU driver 617.42, editor viewport 1920 × 1080, TAA on.
Same build and static camera, 1,001 admitted with zero omitted, complete
residency, complete GPU timestamps, ≥180 warm frames after sizing, 120
distinct completed frames per row. FPS is the frame-counter delta over
a separate six-second interval. Measurements precede the fullscreen change.

| Visibility and path | Frame range | Lighting GPU ms p50 / p95 | Total GPU ms p50 | FPS |
| --- | --- | ---: | ---: | ---: |
| Raster exact, cap 128 | 666–864 | 13.80 / 14.79 | 16.19 | 51.9 |
| Raster exact, cap 1024 | 1099–1341 | 6.13 / 6.18 | 8.06 | 95.0 |
| Raster sampled, cap 1024 | 1209–1443 | 0.82 / 0.88 | 2.85 | 106.0 |
| Ray queries exact, cap 1024 | 470–589 | 35.73 / 35.83 | 38.31 | 25.9 |
| Ray queries sampled, cap 1024 | 1177–1413 | 1.95 / 1.97 | 3.72 | 105.1 |

The 128 cap overflowed 1,514 of 8,160 cells. The 1,024 cap eliminated
overflow on this view. At equal caps the sampling pass saved 86.7% with
raster and 94.5% with ray queries. Payload grew from 2,416,560 to 2,496,156
bytes. Sampled cached assignment took 0.007–0.008 ms median, upload
0.23–0.28 ms. Frame pacing took 5.2–5.6 ms median in the sampled runs.
The original-cap ray-query timing was discarded due to a viewport resize.

These are pilot measurements. Repeated paired trials, sparse cost,
moving lights and camera, light removal, shadow occlusion fixtures and
reconstruction quality remain open. This evidence does not qualify the
feature as a default.

## Fullscreen follow-up

Reuse the queued editor workspace commands, the existing viewport component
and scene canvas, and the normal scene render target request. The window
owns the saved placement and applies monitor changes before frame begin.
The Editor suppresses panels, overlays, selection, menu and footer while
retaining camera input. Runtime only services a window request. There are
no new GPU resources, editor dependencies in Runtime, or saved-layout edits.

During native-resolution validation on `d238d33f` plus these changes, the
window switched but the first 2560 × 1600 scene graph failed its fixed
512 MiB texture declaration allowance. The check includes mutually
exclusive imports and inactive paths. A failed graph prevented the next
editor frame from draining commands. Scene compilation and workflow
validation now use the same capped allowance, preserving 512 MiB at
1080p and scaling at 256 bytes per frame pixel up to 2 GiB. This limits
logical declarations, independent of physical residency. The generic
compiler and explicitly supplied limits are unchanged.

DeferredRenderer checks the requested frame plan before the existing
wait-idle resize, reuses that compiled plan on success and retains the old
target on rejection. It remembers the rejected extent until a different
size arrives. The existing backend still owns swapchain and target
retirement. A physical allocation failure is distinct from graph rejection.
The monitor switch is transient, with the previous window position, size
and maximized state owned by GLFW_WindowSystem.

All 16 focused window and editor command tests passed after CTest preview.
The catalog check found 104 static commands. The fullscreen pipeline
test accepts 2560 × 1600 and 3840 × 2160 and rejects both under an explicit
512 MiB limit.

After rebuilding the editor, pipeline workflow and affected tests, 18
focused CTest cases passed including rejection recovery, TAA history,
capture/resize ordering, workflow invalidation and Editor lifecycle.
The Debug Vulkan ray-query profile and OpenGL exact fallback both switched
from a 1920 × 1080 client with a 1275 × 724 viewport to a 2560 × 1600
client and a matching full-size scene target. A second enable succeeded.
Disabling restored both sizes, every panel and the original split values.
The display uses 150% Windows scaling. Comparing client pixels required
a DPI-aware validation process. The Vulkan run had 10,073 dense cells
including 443 slice fallbacks in fullscreen. Window captures from PIDs
18152 (Vulkan) and 31408 (OpenGL) verify the editor overlays disappeared.
Live checks used the command path. Keyboard shortcuts and multi-monitor
placement were not exercised interactively.

## Candle Dungeon art pass

An additional Debug Vulkan check on textured Sponza captured the original
raster base and scene color after full residency. The second launch closed
during startup. The user prioritized Candle Dungeon. No paired Sponza result.

The fixture generator and its rose-window kit already own the hall, lights,
camera and materials. Inspection of the OBJ importer, material resolver and
PBR G-buffer showed that the original mesh kit omitted UVs. Keep surface
authoring, carvings, metalwork and set dressing local to the offline kit.
Use ordinary material maps with the existing renderer. Preserve all light
and camera records, including their seed and order, and check the new view
at native resolution with ray-query shadows before assessing appearance.
The timing table above measures the original kit.

For repeatable scene comparisons, the native HDR unit covers shader
energy. The Live2D comparator classifies alpha edges and the conveyor
runner owns its own camera replay. Keep the five existing Candle Dungeon
regions next to this fixture and measure the engine's final RGB captures
offline, after MCP verifies the live camera, residency and lighting mode.
Re-use the same region coordinates and 8-code p95 target as above.

The final generator emits 57 OBJ meshes, 14 materials and 17 algorithmic
maps. The 1,000 points, moon and camera compare equal to the original
level. Chipped paving, inlays, wax, carvings, fittings and maps use
independent deterministic sequences. The map baker requires NumPy and
Pillow only offline. Runtime continues to use Asset, PBR and the standard
texture residency path. No new shader or runtime dependency for the art.

`python -B tools/validation/many_lights/prepare_dungeon.py --check --surfaces --json`
passed after regenerating one stale arcade mesh. The SHA-256 prefixes are
`4d7f55648a7f` for lights and camera, `42bd712412d2` for scene data and
`564a602ed29b` for decoded texels. Use the [comparison recipe](../../mcp/README.md#render-profiles)
to repeat the controlled check.

Final Debug Vulkan with validation, TAA, point ray queries and no path
tracing verified both live profiles after warm-up at 1275 × 724, 1,001
lights resident in the scene. The two roots use their normal cluster caps.
`compare_dungeon.py --crypt-view --max-p95 8` on the exact frame 142
(PID 28216) and sampled frame 155 (PID 4924) gave p95 4 and max 100 at
(278, 667). Regional p95 was 5, 6, 5, 1 and 5 respectively. The test
rejected the first pair after 12 commands moving the camera to
(1.08, 1.68, 7.82), yaw −75°, at p95 20. P95 returned to 4 after at
least 54 frames. Earlier the initial move measured 18. Command cadence and
jitter are not frame locked. This is a noise diagnostic, not the ML3
motion gate. The sampled profile also verified at 2560 × 1600 with the
new kit. The separate mist capture used an optional height fog command.

### Revised dungeon timing

Rebuilt KimPeanutEngine RelWithDebInfo on `d238d33f` plus this working tree.
The linker emitted LNK4098 for MSVCRTD. Vulkan mailbox, VSync and validation
off, RTX 4070 Laptop driver 617.42, static crypt_view, 1920 × 1080 viewport,
TAA on, point ray queries, no PT. Both paths use the 1,024 cell cap, 1,001
admitted lights and full residency. Each warmed for at least 180 frames.
Discarded an earlier exact run after the viewport changed. The matched
pair below includes 120 distinct GPU timestamp samples each and separate
six-second quiet FPS windows. No builds or tests during sampling.

| Path | GPU frames | Lighting p50 / p95 ms | Total GPU p50 ms | FPS |
| --- | --- | ---: | ---: | ---: |
| Sampled | 1133–1365 | 2.65 / 2.67 | 5.10 | 96.84 |
| Exact | 459–578 | 49.82 / 50.14 | 52.55 | 17.94 |

Median lighting time decreased 94.7% in this single pair. No repeated
motion performance claim. Placement, Ruff, generated asset checks, a
known-region comparison, size mismatch rejection, and a winding and UV
orientation audit of the 51,422 kit triangles passed. Temporary benchmark
controls and PNG captures are excluded from the source changes.

## Reducing noise in dense cells

Question for the next pass on `4ab7116d` is whether more consistent
coverage of strong lights reduces raw and post-move RGB error without
increasing the budget of 16 scores and three local visibility queries.
Keep the 2% HDR energy check, exact sparse lists, conservative overflow
and complete candidate coverage. Inspect measured CPU rebuild cost and
lighting time separately. Use the authored Candle Dungeon and the same
side pose as above. The existing motion capture is a diagnostic only.

Inspected `BuildClusteredLighting`, `SelectPrimary`, the deferred lighting
shader and pass, the Shader Lab HDR unit and temporal resolve. Keep
candidate ordering with the existing CPU ranker and inverse probability
weights in the fragment estimator. This leaves TAA and the render graph
unchanged. No additional GPU buffers, persistent history or bindings.

The uncached CPU path is also in scope. Measure camera motion separately
from steady frames. Reuse the existing `ClusteredLighting` owner for
CPU allocation capacity. Keep bounds rejection, conservative cell
membership, candidate counts and v2 packed output invariant. Compare
uncached `Prepare` against the prior implementation over the same path.

The deferred fragment forwards only the cell limit to the lighting feature.
Expose its existing tile size through the same interface and compare 96 px
to 64 px on the opt-in root. Hold depth resolution, exact roots, maximum
admitted records and ray budgets fixed. Reject coarser tiles if static
regions exceed the eight-code gate or noise returns to the pilot level.

### Assignment and sampling changes

On the moving camera, the cost was rebuilding and packing every frame.
Compute the expanded radius once per local light, use arithmetic axis
distances for sphere tests, reuse index scratch across cells, and select
the p95 element directly. The existing owner retains CPU word and byte
capacity across camera changes. Clear unused light slots on repack.
FrameContext continues to own the submitted copy.

In a dense stored list, promote the strongest candidate from each of
eight interleaved groups by swapping it to the front. This retains the
whole set, including displaced lights. The shader always considers the
prefix, including the separately shaded primary. Eight stratified draws
cover the rest with inverse inclusion weights. The two reservoirs still
produce at most two additional local BRDF and visibility evaluations.
An overflow slice has no ranking and uses all 16 strata. No new layout,
history, synchronization or RHI dependency.

### Isolated CPU results

MSVC x64 RelWithDebInfo flags, baseline source at `4ab7116d` and the
working tree. A local harness under `build/ml-assign-bench` used the
engine camera and light encoder with 1,001 Candle Dungeon records at
1920 × 1080, 16 depth slices and a 1,024 cap. After 16 warm poses,
interpolate 120 views from crypt_view to (1.08, 1.68, 7.82), yaw −75°.
Repeat in reverse configuration order, with no concurrent builds or
tests. Time uncached `ClusteredLighting::Prepare` including packing,
excluding upload, rendering and presentation. All six runs had zero
dense overflows. Discard earlier runs that overlapped unrelated builds.

| Sampled configuration | Median ms, two runs | p95 ms, two runs | Mean bytes |
| --- | ---: | ---: | ---: |
| Original 64 px | 20.198 / 20.166 | 26.448 / 22.856 | 3,525,294 |
| Updated 64 px | 7.553 / 7.639 | 8.227 / 8.817 | 3,525,294 |
| Updated 128 px | 2.222 / 2.187 | 2.575 / 2.682 | 1,069,305 |

The sampled root opts into 128 px tiles, reducing 8,160 cells to 2,160
at 1080p. Other roots retain 64 px. The assignment reduction applies
when the view changes. A stationary camera already reuses assignment.

### Quality checks

Debug Vulkan with validation, MCP on the Default desktop, full texture
residency at 1275 × 724. Verified `many_lights_rt` and the exact
`ray_query_shadows` control after warm-up. Path tracing off. All 1,001
records admitted. The table gives p95 absolute RGB differences against
exact in 8-bit codes. TAA was enabled for still, after the last of 12
camera steps, and after at least 46 settling frames. Raw used TAA off.

| Sampling | Still | After step | Settled | Raw front | Raw side |
| --- | ---: | ---: | ---: | ---: | ---: |
| Original 64 px | 5 | 21 | 5 | 42 | 41 |
| Promoted 64 px | 3 | 15 | 4 | 28 | 31 |
| Promoted 96 px | 3 | 14 | 4 | 29 | 31 |
| Promoted 128 px | 4 | 15 | 4 | 30 | 33 |

At 128 px the still chandelier, left pier, gate, floor and candles
scored 7, 2, 5, 1 and 5. Raw left pier improved from 71 to 23. The
worst still error was 112 and the post-step maximum was 222. Reject
a side capture with camera drift. The repeated side pair verified the
pose modulo 360° and had identical base color. Captures use the
`ml-variance-` prefix in the validation directory, with final front
and side PIDs 14420 and 11840, exact references 34952 and 28844.
The MCP snapshots do not lock TAA jitter or cover 120 consecutive
moving frames. Motion noise remains visible. Keep sampling opt-in.

Rebuilt the Debug editor and affected tests. Previewed targeted CTest
names with `-N`, then ran 22/22 passing with native Shader Lab enabled
via `KPENGINE_RUN_SHADER_LAB_GPU_TESTS=1`. The HDR test checks both
ranked and overflow domains over 256 phases within 2% of exact regional
means, plus a two-emitter case over eight phases. Seven deferred shader
variants compiled with `glslangValidator`. No Vulkan validation errors
in the final capture runs.

### Release integration

The working tree included parallel particle, gameplay, terrain and UI
edits. The first RelWithDebInfo build encountered an in-progress
`GetParticleSourceSink` declaration. Two launches subsequently exited
before readiness with a text submit validation error. The object for
`ui_control_validation.cpp` predated a change to the UI control layout.
Rebuilding UIWidgets and relinking KimPeanutEngine resolved the error
without changing UI source.

MCP verified the Vulkan `many_lights_rt` profile on the Default desktop,
1920 × 1080 editor viewport, static crypt_view, RTX 4070 Laptop GPU,
driver 617.42. Mailbox, VSync off, TAA on, point ray queries, no path
tracing and no validation layer. After at least 180 warm frames with
complete texture residency, PID 28704 had 1,001 admitted, zero omitted,
2,160 cells, no overflow, a maximum of 490 locals in a cell and a
792,792 byte payload, down from 2,496,156 at the original pose.
The run overlapped another CTest session and provided no timing evidence.

After other builds and tests cleared, repeated the same setup with PID
33556. Warmed from GPU frame 486 for more than 180 frames. A separate
six-second interval measured 105.44 FPS. In 120 distinct complete GPU
samples from 1431–1668, median / p95 in ms were 2.526 / 2.540 for
deferred lighting, 4.541 / 4.969 for total GPU, 9.489 / 10.161 for the
frame and 4.210 / 5.772 for pacing. Cached assignment took 0.009 / 0.018
and upload 0.093 / 0.152. All samples reused the grid. The older
96.84 FPS result above came from a different build and session. The
isolated CPU comparison establishes the rebuild saving. End-to-end
motion FPS and a paired GPU speedup remain unverified.

As an exact-mode cross-check, ran both standalone binaries with 64 px
tiles, 16 warm poses and 30 measured poses. The three packed probes
(start, middle, end) had the same combined hash `94545564f084fdb6`,
with matching mean bytes and summed dense counts.
