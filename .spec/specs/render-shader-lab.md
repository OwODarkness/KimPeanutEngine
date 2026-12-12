# SL1 — Shader Lab pilot

- **Status** — Active by explicit request. The pilot uses current RG2–RG4
  contracts. [Graph acceptance](../../docs/render/render_graph/TODO.md#completion-program) remains separate.
- **Owner** — Render with Runtime command, Asset/Resource and Graphics consumers.
- **Parent** — [Render roadmap](../../docs/render/TODO.md#shader-sandbox).
- **Design** — [Slots, quality, commands and metrics](../../docs/render/.plan/SL1.md).
- **Evidence** — [Source checks, controls and runtime measurements](../journal/2026-12-12-render-shader-lab.md).

## Objective and current state

Let a model compare two shaders on identical real inputs, explain visible
differences and attribute cost without rebuilding or reloading a scene per
trial. RG2 exposes measurements and metadata, RG3.6 describes CPU candidates,
and RG4 exercises renderer generations. The pilot adds one live SSAO capture slot and two synthetic cases.

## Scope and ownership

Use synthetic inputs for isolated shader tests and one frozen frame with
private results for the SSAO replay. Reuse
`NativePipelinePassContract`, `RenderGraphExecutor`, `GraphPassObservation`
and `RenderProfileWindow`. Keep the split-plane binding adapter with
`ScreenSpaceAoPass`, which knows the actual descriptor interface. Keep the
experiment, limits and evidence with a Render session that outlives a graph
frame. Keep command dispatch in the existing registry. Asset/Resource prepare
programs. Graphics owns device operations and completion. Render Capture
provides previews. The session owns no compiler, file loader or Editor API.

### Implementation boundary

Rechecked `DeferredRenderer` bindings, `ComputeIndirectFixture`, pipeline
activation, the command registry and both readback queues. Capture only
unambiguous last-written AO and GI versions while their physical targets are live.
Reuse the Graphics submission readback queues for native planes. The lab
owns frozen inputs and a one-draw graph because its lifetime crosses frames.
The facade selects dedicated frames and retained presentation. Keep
descriptor policy in the pass owners and sample comparisons outside them.

No production promotion, arbitrary GLSL injection, saved fixture format,
temporal replay or full live lighting capture in this pilot. Single-shader
tests require native HDR result readback. A live camera sweep
validates integration separately. The [sandbox overview](../../docs/render/.plan/shader-sandbox.md)
owns later scope.

## Stages and acceptance

1. **Test one shader and isolate a symptom**
   - [x] Individually select [lighting and GI cases](../../docs/render/.plan/SL1.md#one-shader-per-unit-test).
     Each runs one real shader draw with synthetic bindings, no scene or
     other rendering passes, and a native HDR assertion. Apply deliberately
     wrong oracles to the actual output and require rejection.
   - [ ] Deliberately break
     light direction and GI fallback in test variants and detect both errors.
   - [x] Measure linear GI values in Sponza and Cornell. Run closed, lit, open
     and reclosed controls on the two-room fixture and verify the input loader.
   - [ ] Demonstrate the [scene reduction workflow](../../docs/render/.plan/SL1.md#gi-example-from-sponza-to-cornell-box)
     using a controlled GI defect. Preserve the original failure and a
     negative control. A clean Cornell run cannot close a Sponza issue.
2. **Discover and instrument**
   - [ ] From the running registry locate the live filter, resolved ports,
     three bindings and upstream work. Explain disabled, stale, ambiguous and
     unsupported selections. No additional passes, query scopes or copies when idle.
   - [ ] Freeze quality policy, reference provenance, comparison masks,
     performance and memory limits before seeing candidate results.
3. **Freeze and establish identity**
   - [ ] Test all 256 R8 codes, asymmetric corners, normal signs and depth
     values near the background cutoff. Fail unsupported precision explicitly.
   - [x] Freeze inputs and reference from one submitted, completed frame.
     Repeat A/A with zero differing R8 codes, unchanged fixture and accepted
     generation, independent storage and zero upstream scene-pass execution.
4. **Exercise the slot and quality checks**
   - [x] Compare prepared 5×5 and 3×3 variants. Report effective artifact IDs,
     matched timing windows, pixel errors, worst regions, memory and latency.
     Repeat 20 warm trials with one fixture and no C++ rebuild or restart.
   - [ ] Pass known constant and background cases. Reject injected halo,
     contact loss, blur and flicker controls under the [quality suite](../../docs/render/.plan/SL1.md#first-quality-suite).
     Missing reference, region or pose must leave the corresponding claim unverified.
   - [ ] Test missing timestamps, delayed cross-generation results, noisy A/A
     trials, CPU regressions and over-budget candidates. A cheap failure cannot win.
5. **Recover and verify live**
   - [ ] Inject preparation, allocation, recording, submission and readback
     failures. Cancel, resize and close with work in flight. Verify bounded
     retirement, no stale publication, usable presentation and valid histories.
   - [ ] Exercise a reviewed prepared variant in a separate matched scene run.
     Check final color, motion, AO-off parity and restoration. Report isolated
     and integrated findings independently. No speedup is required to prove
     the harness correctly detects a regression.

## Validation plan

Use [Levels 1–3 and affected Level 4 consumers](../../docs/validation_matrix.md).
Before running CTest, build affected targets serially and preview selected
names and counts with `ctest --test-dir build -C Debug -N -R "<pattern>"`.

| Change | Test owners to select from |
| --- | --- |
| Isolated lighting and GI draws | `ShaderLabGpuTest` fixture with per-case selection, real device and validated half-float readback |
| Ports, versions, hazards, timing identity | `RenderPipelineTest`, `RenderGraphTest` |
| Capture, distributions, activation and fullscreen bindings | `RenderPassScheduleTest`, `RenderSystemTest` |
| Native registry, recipes and preparation | `RenderCommandProviderTest`, `PipelineWorkflowTest`, `RenderAssetPreparerTest`, [MCP catalog](../../mcp/test_command_catalog.py) |
| Changed backend contracts | `GraphicsContractTest`, `GraphicsSmoke` |

Use MCP first with visible Default-desktop Debug Vulkan validation and OpenGL.
Run R7 and canonical `level/sponza.level` after residency settles, saving
`base_color`, `scene_color` and AO previews under `save/screenshots/validation/`.
Use rebuilt RelWithDebInfo for [paired benchmarks](../../docs/render/.plan/SL1.md#two-measurement-policies).
Keep builds, tests and image export outside measurement windows.

## Risks and open questions

Verify sampled depth round trips, timestamp resolution and retained-image
presentation on both backends. Calibrate budgets against controls per fixture.
A single view cannot establish temporal stability. Quality thresholds and
reviewed reference images remain to be established during implementation.
