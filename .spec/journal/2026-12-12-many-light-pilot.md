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
