# Shader Lab implementation and validation

- **2026-12-12** — The user requested implementation after the planning checkpoint. This pilot is independent of the broader RG8 gate.
- [Spec](../specs/render-shader-lab.md) · [Render roadmap](../../docs/render/TODO.md#shader-sandbox)
  · [SL1](../../docs/render/.plan/SL1.md)

## Planning findings

Inspected the command descriptors, graph inspection, RG4 transactions, shader
preparation, AO bindings, renderer targets, profile collection, readback,
lighting and R7 quality tools. The checkout advanced from `40ebf37c` to
`6321ddf5` during inspection. Reviewed the affected file list and left unrelated
work alone. Read Falcor's graph header, minimal path tracer script and GPU test
header at the [pinned revision](../../docs/render/.plan/SL1.md#reference-and-scope).

Extended the existing Shader Sandbox plan with an SSAO pilot ahead of lighting.
The stateless filter needs three sampled planes, one scalar output and no
camera block. Deferred lighting also needs light and cluster records, shadow
and environment bindings, and an HDR comparison. The command registry and
graph own discovery and attribution. Frozen storage and paired measurements
require a separate session lifetime. Both backends limit profiling to one
graph per frame. The proposal uses dedicated replay frames.

## Quality control

Ran an in-memory Python calculation with NumPy and
[`conveyor_reference_metrics.quality`](../../tools/validation/r7/conveyor_reference_metrics.py).
Set a 720×1280 array to 255, set `[260:460,639:641]` to 191, and compare it
with a constant 255 array. Divide by 255 for the metric. The full-image
PSNR is `-20 log10(RMS)`. Use `[258:462,637:643]` for the local edge mask.

The 400 changed pixels yielded 45.632 dB PSNR and 0.02778 mean absolute R8
error. Contact contrast fell from 64 to 0 and local reference edge gain was
zero. This synthetic negative control tests metric sensitivity. It provides
no measurement of engine rendering quality or GPU performance.

## Validation and remaining work

Level 0 planning only. No public API, dependency, lifetime or runtime change.

- `./tools/agent/placement.ps1` passed before and after edits on the plan
  paths and five source owners, searching for `ScreenSpaceAoPass::RecordFilter`,
  `RenderGraphObservationCollector::Publish`, `NativePipelinePassContract`,
  `render.graph.pass` and `ssao-raster`.
- An inline `python -X utf8 -B -` check resolved 74 local links including
  17 anchors across the new documents, overview and changed index sections.
  All three JSON examples parsed. The four existing commands matched the
  generated catalog. Checked shader bindings, kernel bounds, memory and
  metric arithmetic against the local declaration and shader.
- Scoped `git diff --check` passed. Checked new files for whitespace separately.
  No build, CTest, runtime capture or benchmark ran for this documentation change.

The next implementation review must confirm RG8 status, reference images,
quality thresholds, sampled depth fidelity and backend retirement behavior.

## Follow-up on shader units and scene isolation

Added isolated GPU case designs for a directional light and GI composition.
Reviewed the production GLSL, binding and light packing code, the fake
fullscreen tests, real graphics smoke setup and RGBA8 readback limitation.
The new case runner and bounded half-float readback are proposals. The
existing SSAO pilot remains the first graph capture.

The reduction procedure retains Sponza as the source case and chooses
Cornell Box or the sealed partition based on the symptom. The Cornell
probe configuration overrides origin and spacing. A clean run there
cannot rule out a defect triggered by another probe layout.

An inline Python check verified the analytic light expectations and binary16
rounding, the exact GI confidence series 2, 1.75, 1.5 and the different probe
settings. The updated documents resolved 94 local links including 22 anchors.
No shader executed and no Sponza or Cornell defect was asserted or measured.

## Implementation on 2026-12-12

The implementation request superseded the proposal's implementation gate.
The checkout was `6321ddf5` with concurrent Live2D, WebGL2, editor and TAA
work. The staged catalog includes six new Shader Lab commands and picks up
three geometry commands already in the base revision. Generating from the
staged source snapshot kept the two uncommitted Live2D additions out of
the commit. The full working tree catalog still includes those additions.

### Ownership and limits

- Reused compiled instance ports, graph observations, executor outcomes and
  render target bindings. `ShaderLabCapture` handles the supported last-written
  versions. It rejects later writes. Adding a graph copy pass would only be
  useful for earlier versions that the pilot declines.
- `RenderSystem` routes the existing registry to a render-owned session.
  Queue, cancellation, frozen textures, one-pass replay, reports and the
  control distribution stay in the lab. `PipelineActivation` updates the
  submission serial on retained presentation so later rollback waits for
  the last lab frame. Trial activation and ordinary scene recording stay
  outside private draws. The lab consumes its own timestamp generations.
- Pass owners share lighting and GI layouts, GI constants and AO bindings.
  Asset/Resource prepare one additional built-in shader variant at startup.
  No shader source loader, extra engine or new build dependency was added.
  Core exposes the existing binary16 conversions. Graphics owns staging,
  synchronization and platform row order. Screenshot payloads remain RGBA8.
  Limits are one live fixture, one active operation, 16 reports, 128 MiB for
  the selected native readbacks and 1,000,000 pixels per GI region.
- Reviewed available controls in `tools/validation/gi5`. The offline
  [comparator](../../tools/validation/shader_lab/README.md) reads per-frame
  native reports directly. Only the optional array path uses NumPy. Source
  levels stay unchanged. Realtime GI requires PT off.

### Checks

Ran `tools/agent/placement.ps1` before edits and for final ownership review.
Built Debug serially with `cmake --build build --config Debug --target`
and `/m:1` for KimPeanutEngine, RenderCommandProviderTest, RenderSystemTest,
RenderPassScheduleTest, ShaderLabGpuTest, RenderGraphTest, RenderAssetPreparerTest
and GraphicsContractTest. An initial narrowing conversion in the Vulkan
aspect mask was corrected. A link during parallel source authoring preceded
the final comparison implementation. Rebuilding the affected objects resolved it.

After preview with `ctest --test-dir build -C Debug -N -R`, the 118 selected
contracts passed with `--output-on-failure`. Groups cover lab metrics,
Render command providers, graph frame finalization and delayed timings,
GI inputs, activation including retained-image retirement, RenderSystem
lifecycle, fullscreen resources, readback contracts, capture, mipmaps and
both asset catalog and preparation. Ran four additional real-device cases
outside the sandbox on Default with `KPENGINE_RUN_SHADER_LAB_GPU_TESTS=1`
and `-R ShaderLabGpuTest`. No cases skipped. Each checks one draw per input,
real RGBA16F output and rejection by an intentionally mismatched oracle.
The Vulkan fixture queries the validation diagnostic at teardown.

`python tools/command/generate_catalog.py --check` verified the catalog.
`.venv/Scripts/python.exe -B -m unittest discover -s mcp -p test_command_catalog.py`
passed five tests. System Python lacked the correct MCP package, so the
repository environment was used. `python -B tools/validation/shader_lab/gi_isolation_test.py`
passed six synthetic controls, including all three verdicts.

### Live Debug evidence

MCP launched on port 37471. Checked Default desktop for each process.
Vulkan Debug had normal validation enabled. The logged shader-interface
warnings include unused vertex outputs. No validation error was observed in
the examined Vulkan run logs. Used the authored camera at 1533×857, no PT,
effective ray-query shadows on Vulkan. The 3×3 shader ran only inside
the lab. These are correctness observations.

- R7 raster — lighting at the center produced 0, 0, 0.30859375 and 1.234375
  for disabled, reversed, unit and 4× inputs. GI confidence 0, 0.5 and 1
  returned exactly 2, 1.75 and 1.5 with alpha 0.75. Each step had one draw.
  AO frame 1792, serial 1793, replayed exactly. Ten A/A and ten A/B quick
  comparisons alternated on fixture 3. All controls were exact. Each
  candidate changed 20,747 of 1,313,781 codes, maximum 35 at (803,667),
  p95 zero. This illustrates why the global p95 is insufficient.
- Textured Sponza, `pipeline/gi5.renderpipeline` — after reconnecting while
  startup completed, tracked residency was complete (469,882,996 bytes).
  Effective GI mode 3. The unchanged filter replayed exactly. The candidate
  changed 640,268 codes with p95 6 and maximum 47 at (310,566). There was
  no background silhouette support in this view. A missing edge score is
  unmeasured. The experiment returned to scene rendering. Captured base color,
  scene color, both AO views and diffuse irradiance under
  `save/screenshots/validation/shader-lab-1212-sponza-vk-*.png`.
- Sponza frame 5177 and `gi2_cornell.level` with `gi5_cornell.renderpipeline`
  frame 451 each produced paired linear source and irradiance statistics at
  (728,390), 64×64. Both used effective world GI and complete tracked
  residency. These are independent checks of the measurement path. They do
  not establish a shared defect.

### Partition intervention

Used the authored `gi5_thin_wall.level`, GI5 world mode, a 500×360 region
at (516,256), and the poses from `validate_gi5.py`. Kept camera 8 at
(1.5,1.5,0.5), pitch −10°, yaw −90°, except for the lit reference at x=−1.5.
Moved actors 6 and 7 apart for the open state, restored them to x=±0.025
and restored the camera. Allowed at least 120 frames for closed and lit and
160 for open and reclosed. No source edits. The Python loader accepted
all four real measurement reports.

| State | Frame | Irradiance mean | p95 | Direct source maximum | Mean / lit |
| --- | ---: | ---: | ---: | ---: | ---: |
| Closed | 1707 | 0.00074508 | 0.00605392 | 0 | 0.00014118 |
| Lit control | 2330 | 5.27748607 | 6.91406250 | 2.16601563 | 1 |
| Open | 3359 | 1.70087483 | 2.83984375 | 0.86425781 | 0.32228883 |
| Reclosed | 4458 | 0.00083633 | 0.00685883 | 0 | 0.00015847 |

Opening the partition raised the signal and reclosing suppressed it.
No issue-specific original failing case or known-good leakage budget was
provided, so no Sponza defect or improved quality is claimed.

### Live correction and final checks

On the first OpenGL run, the initial native copy failed and a retry matched.
The GL readback path now separates earlier context errors from staging and
collection errors. A fresh R7 run logged 0x0502 before the first copy.
The origin of that earlier context error remains unknown. Cancellation of
a running benchmark left the fixture usable by the next command.
The pre-finalization capture metadata now reads the executor outcome directly.
The original timestamp collector saw 7/8 samples on the final GL arm. The
lab allows eight additional frames to drain delayed timestamps, with no
additional measured draws. Fresh Debug OpenGL R7 first capture and A/A
were exact. Every quick arm received 8/8 GPU timings. The 3×3 candidate
changed 20,706 codes and peaked at 8 on this separate GL fixture.

Rebuilt both configurations serially after the corrections. The optimized
link reported LNK4098 for MSVCRTD on the first build. The final incremental
builds succeeded. The 118 contracts passed on the repeated run. After the
final observation and timestamp edits, the four device tests passed again.
The new boundary data showed the geometry and SSAO estimate producers
with resource versions. The last Vulkan Debug Cornell run rejected an
oversized region, returned the three GI composition producers and effective
mode 3 on a valid region, and passed both unit cases. Checked placement,
scoped whitespace, local
Markdown links, anchors and JSON command examples against the catalog.

### Isolated timing evidence

On the same dirty `6321ddf5` checkout, used a rebuilt RelWithDebInfo engine,
normal optimized Vulkan configuration without Debug validation, NVIDIA
GeForce RTX 4070 Laptop GPU (617.42), raster R7 camera (0, 2.3, 5.6),
1533×857, PT off, ray-query shadows active, complete tracked residency
(117,559,320 bytes before capture). No builds, tests or captures during
measurement. The lab froze frame 3380, serial 3381, fixture 1, graph
`1/5/101e50d4c74d006b/raster/ssao/ssao_filter`, source revision
`5c5bd2d5818240a4`. The original and radius-one artifact hashes start
with `1a26e8c949ac` and `6f8160cee444`. Each comparison used AB, BA, AB.
Each arm had 16 warm-ups then 120 measured frames. The control ran during
frames 3880–4689 and the candidate comparison during 5187–5996 including
intervening drain and warm-up frames. CPU and GPU coverage was 360/360
per arm. After release, frame 6794 still reported complete residency and
ray-query shadows.

| Comparison | GPU p50 A / B (ms) | GPU p95 A / B (ms) | Paired B minus A (ms) |
| --- | --- | --- | --- |
| 5×5 vs 5×5 | 0.802576 / 0.742144 | 1.721917 / 1.642202 | +0.117136, −0.060432, +0.000224 |
| 5×5 vs 3×3 | 0.858752 / 0.321872 | 0.894250 / 0.401955 | −0.214176, −0.536880, −0.509104 |

The candidate reduced isolated GPU median by 62.5% in this capture and
each paired saving exceeded the observed control spread. CPU recording
p50 rose from 0.0273 to 0.0288 ms and p95 from 0.034515 to 0.04082 ms.
The overall image p95 stayed zero, but 20,784 pixels changed, including
56 silhouette pixels. The worst pixel (803,667) moved from 174 to 147.
The verdict was `quality_tradeoff_requires_live_review`. No pass was
promoted. The isolated number cannot establish whole-frame performance,
visual improvement or motion stability.

Remaining checks include exhaustive R8 round trips, failure injection and
resize during GPU work, calibrated scene-specific budgets, real failing GI
pairs, a motion sequence and live candidate final color. Full repository
CTest and general GPU smoke were outside this focused selection.
