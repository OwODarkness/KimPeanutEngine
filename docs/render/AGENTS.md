# Render Module Documentation Guide

This directory documents the Render runtime module. Read the repository
[agent contract](../../AGENTS.md), this guide, and the relevant submodule
guide before changing Render documentation or implementation.

## Boundaries

- Render owns scene policy, `RenderWorld`, materials, cameras, pass scheduling,
  logical render targets, and render-ready descriptions.
- Asset owns file identity and CPU-side asset lifetime; Resource owns derived
  CPU artifacts; Graphics/RHI owns GPU allocation, synchronization, and native
  API translation.
- Render documentation must not make Gameplay own Render handles or make
  common Render/Graphics contracts expose Vulkan/OpenGL implementation types.

## Shader Lab workflow

Start with one testable question. For example, does a wall leak indirect
light when the direct source is blocked? Identify the affected pixels, the
expected result and the tolerance before changing the shader. For a new
feature, define a small reference case with a known expected result.

### Find the producer

1. Follow the [runtime validation rules](../../AGENTS.md#build-and-validation).
   Use [MCP render discovery](../../mcp/README.md#render-profiles) before
   launch. For Aurora GI choose `render_profile="rtgi"`. Use `"path_tracing"`
   only when a path-traced render is intended. Verify the live profile after
   warm-up. Ray-query shadows can be active in a raster or Aurora GI scene.
   Record the original fixture, camera,
   viewport, pipeline, effective RT mode and settled history or residency.
   Preserve a baseline image or measurement of the symptom.
2. Use [graph inspection](.plan/SL1.md#what-a-model-can-inspect-today) to trace
   the affected output to its last writer and inputs. Check whether the pass
   executed. A graph snapshot preserves metadata only.
3. Call `execute_engine_command(command="render.lab.describe", arguments={})`.
   Read `data.lab.capabilities`, `unit_cases`, `selection`, `gi_selection` and `busy`.
   The `available` flag applies only to SSAO replay. The editor's
   [Shader Lab tab](../command/usage.md) follows accepted agent experiments.

### Run one experiment at a time

If MCP returns a pending command, resolve its request ID with
`poll_engine_request`. For each accepted mutation, use the returned
`data.lab.experiment` as `experiment` in `render.lab.report` until
`data.lab.terminal` is true. Check `state` and `reason` before interpreting
the result. See the [command examples](.plan/SL1.md#command-loop).

Choose the smallest test that preserves the suspected cause.

- **Light or GI math.** Send `render.lab.run` with only
  `{"case_id":"lighting.directional.normal_incidence"}` or
  `{"case_id":"gi.compose.confidence"}`. Check `passed` and compare each
  step's `actual` and `expected`. A passing unit covers only those inputs.
- **Particles.** Start with the `particles` profile. Run
  `{"case_id":"particles.candle"}` and inspect all five controls. Then
  [measure the live trail and replay the candle](../../tools/validation/shader_lab/README.md#candle-sessions).
  Check contact with the projected wick, depth, color, taper and repeatability.
  Compare tick pace with elapsed time and inspect tip speed, reversals,
  brightness and width separately. A held image cannot establish cadence.
  Use the `candle_dungeon_particles` profile for a dense scene after the
  single candle. Keep its graph fixed for mesh and particle measurements.
  Report whole-frame time, G-buffer, particle CPU recording and GPU time,
  visible counts, upload bytes and run-to-run spread. Keep missing timings null.
- **SSAO filter.** With raster SSAO active, pass the current nonempty
  `selection` to `render.lab.freeze`. Require a completed report with
  `passed=true` and `identity.max_code=0`. Use its `fixture` in two
  `render.lab.run` calls with `policy=quick`. Run `candidate=production`
  as the control before `candidate=ao.radius1`. Inspect `verdict`, `reasons`,
  `error.max_code`, `error.edge_changed` and `error.worst`. A null edge
  metric means the frame provided no edge evidence.
- **GI leakage.** Pass `gi_selection` as `selection` to `render.lab.measure_gi`
  with a top-left pixel rectangle `x, y, width, height`. Compare linear source
  and irradiance using the [GI isolation procedure](../../tools/validation/shader_lab/README.md).
  Preserve the trigger from Sponza. Use `gi5_thin_wall.level` for partition
  leaks or a Cornell box when it reproduces the same failure. A clean reduced
  scene leaves the original issue open.
- **Other passes.** Frozen replay currently covers only the SSAO filter.
  Use a deterministic scene comparison and change one variable. For
  [water dispersion](../../.spec/journal/2026-12-12-transparent-water.md#runtime-observations),
  hold the same wave and camera, then compare equal and per-channel
  refractive indices.

### Verify the result

- For performance claims, rebuild RelWithDebInfo and run a `benchmark`
  production control before the candidate on the same fixture. Compare
  complete paired windows against control noise using the
  [measurement rules](.plan/SL1.md#two-measurement-policies). Debug and
  quick timings are diagnostic.
- Use `render.lab.release` with `experiment` to cancel your active run or
  with `fixture` to free your idle capture. Poll through completion. If the
  selection changed, discover it again and capture fresh inputs. Leave
  other callers' experiments and fixtures intact.
- Return to the original scene with the lab idle. Check final color, the
  affected region and motion where relevant. Report the experiment ID,
  baseline and candidate values, image evidence, any live timing change
  and what remains unverified. Restore temporary controls.

## Documentation layout

- `PLANS.md` is the Render architecture and submodule map.
- `TODO.md` is the Render-level cross-cutting roadmap and submodule index.
- Each submodule has its own `AGENTS.md`, `PLANS.md`, `TODO.md`, and `.plan/`
  stage files when the work is substantial.
- `PLANS.md` describes architecture and policy. Concrete stage design belongs
  in `.plan/<stage>.md`; it must not be expanded into a second roadmap.
- `.spec/specs/` and `.spec/journal/` remain the centralized execution spec
  and factual implementation journal. Do not duplicate journal entries here.

## Change workflow

1. Read the module `PLANS.md`, `TODO.md`, and the affected submodule guide.
2. Preserve links between architecture, stage design, roadmap, spec, and
   journal instead of copying the same content across layers.
3. Keep TODO entries concise: goal, acceptance condition, status, and links.
4. Put dated implementation notes, commands, results, investigations, and
   remaining risks in the matching `.spec/journal/` file.
