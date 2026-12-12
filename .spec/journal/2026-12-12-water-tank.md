# 2026-12-12 — Water tank

## Outcome and boundaries

[Task and design](../specs/water-tank.md). The tank is an opt-in root with
a single scene-color export. Launch the Debug correctness fixture from the
repository root with the following arguments.

```powershell
.\build\Debug\KimPeanutEngine.exe --mode scene3d --graphics-api vulkan --startup-level level/water_tank.level --render-pipeline pipeline/water.renderpipeline
```

Use the same arguments with OpenGL to compare the two implementations.
Set `predict.parameters.freeze_frame` in the water root to 12 before
startup to hold 200 ms, or 0 for animation. Live playback bounds each
substep to 1/120 s. Slow frames can stretch the six-second simulation cycle
in wall time. A held simulation still supports a moving camera.

## Implementation

- Compared the terrain hydraulic bake, TemporalAaPass history, GiComposePass
  fullscreen drawing, and the graph's fixed texture providers. The GPU
  surface needs its own evolving state. The first iteration placed timing
  with the draw pass. Moved the simulation to Physics after review.
- Physics owns the cell layout and integration parameters, motion and the
  nonlinear shallow water kernel. The shader uses shared face fluxes,
  reflective wall states, a moving pressure footprint and transported foam.
  The solver runs on the GPU. The CPU makes two small value samples per
  frame, so there is no dedicated worker or CPU readback.
- Render reuses the prepared artifact, frame uniforms, fullscreen resources,
  graph transitions and submission gate. History is read-only through both
  steps. Rejection discards the pending clock and candidate texture contents.
  Targets and pipelines are local to the renderer and released with its
  regular pass cleanup. The default pipeline has no water program dependency.
- A procedural white sculpture and the solver use the same vertical pose.
  The water surface is a bounded height field. Spray follows analytic arcs.
  The optics approximate refraction, absorption, reflections and caustics.
  There is no two-way rigid-body coupling, air simulation or overturning
  liquid volume. The fixture does not ingest arbitrary meshes.
- Live captures exposed low contrast at the waterline and overly uniform
  crests. Refined the pressure footprint, lighting, glass and framing.
  Camera rays support perspective and orthographic projections.

## Numerical checks

An exploratory CPU mirror of the shader with float16 storage exercised the
updated pressure jet and foam on a 192 by 192 grid. At 1/120 s per step
over 12 simulated seconds, the maximum absolute change in mean elevation
from reset was 0.00000303. At 1/240 s over six simulated seconds it was
0.000102, about 0.013% of rest depth. Both runs stayed finite, with foam
in [0, 1] and elevation within ±0.24. These are CPU estimates, separate
from the unit tests and live GPU observations. Half
precision and the bounded face transfers do not guarantee exact volume
conservation after rounding.

## Validation

Working tree based on `931fd8cb`. Other work in the checkout was left
in place. The Debug build completed with the following selection.

```powershell
cmake --build build --config Debug --target KimPeanutEngine PhysicsUnitTest RenderPipelineTest RenderSystemTest RenderPassScheduleTest -- /m:1
$pattern = '^(WaterTankSimulationTest|PipelineCompilerTest|WaterTankPassTest|PreparedRenderAssetCatalogTest|RenderSystemLifecycleTest\.(AppliesCopiedPathTraceSettings|CharacterizesFrameCapture|TaaHistory|.*Pipeline|.*Graph)|RenderSubmissionExecutorTest)'
ctest --test-dir build -C Debug -N -R $pattern
ctest --test-dir build -C Debug -R $pattern --output-on-failure
```

The preview selected 32 tests. All 5 Physics and 27 Render tests passed.
Both fragments linked against the existing fullscreen vertex stage with
`glslangValidator -V -l` and `-G -l`. The generated modules passed
`spirv-val` for Vulkan 1.0 and OpenGL 4.5.

Debug scene3d runs used the engine MCP on the Default desktop. The fixture
camera produced 1275 × 724 scene color, with path tracing and ray-query
shadows both off. The Vulkan process loaded the Khronos validation layer.
The graph reported four executed passes, valid history, 36,864 cells and
884,736 bytes of state payload. Runtime captures are under
`save/screenshots/validation/` and excluded from Git.

- At 200 ms, `water-tank-vk-12.png` and `water-tank-gl-12.png` differed
  by 0.0152 mean absolute 8-bit channel levels. The 99th percentile was 1,
  maximum 51. This measures cross-API agreement, not physical accuracy.
  The OpenGL repeat was identical. A Vulkan repeat with a changed camera
  was excluded from the fixed-camera comparison.
- At 316.67 ms, `water-tank-vk-19.png` and its repeat at render frames
  538 and 1115 were pixel-identical. The impact, spray, refracted body and
  waterline were inspected. Orthographic viewing was not checked live.
- Restored `freeze_frame` to 0. Vulkan captures `water-tank-vk-live.png`
  and `water-tank-vk-live2.png` show moving boundaries and a changing pose.
  The graph reported different simulation phases with valid history.
- The Vulkan `r7_raster_fixture` and `raster` root rendered under validation
  with path tracing off and ray-query shadows on. The G-buffer, deferred
  lighting, SSAO, TAA, diagnostics and presentation executed without water
  passes. See `water-tank-raster-control.png`. The checked Vulkan logs
  showed no validation errors. All launched runtimes were stopped.
- Ran `tools/agent/placement.ps1` on the affected owners before editing and
  during final review. Structural checks and scoped `git diff --check`
  passed. No performance sampling or full-suite run was performed.
