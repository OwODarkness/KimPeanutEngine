# GP10 — Particle system acceptance

**Candle implementation · 2026-12-12 · Gameplay with Asset, Runtime and Render**

[Parent roadmap](../../docs/gameplay/TODO.md#gp10--3d-particle-system) ·
[Design and example emitter](../../docs/gameplay/.plan/GP10.md) ·
[Validation matrix](../../docs/validation_matrix.md)

## Objective and scope

Demonstrate a repeatable, moving, depth-occluded candle flame on Vulkan
and OpenGL. The starting engine has fixed Gameplay ticks, typed sources,
frame storage and [transparent raster](../../asset/pipeline/raster/transparent.renderpipeline).
The new emitter, particle source and draw pass are opt-in. Test an otherwise
empty candle level first, then the many-light level. The user's requested
fixture scope excludes Sponza.

Gameplay is the only simulation clock. Render sees immutable values. Graphics
owns GPU lifetime. Reuse the level transaction and existing target graph.
Keep generic effect assets, textured alpha sprites, an editor graph, GPU
simulation and changes to the common RHI outside this first delivery.

## Stages and acceptance

- [x] **GP10.1 · Headless simulation.** Use the [example](../../docs/gameplay/.plan/GP10.md#gp102--authoring-and-publication)
  at 120 Hz. Compare counts below and hash named sample fields after restart
  on the same build. Changing the seed should change velocity. Reordering
  unrelated emitters or pausing must leave the sampled state unchanged.
  With spread disabled, compare each axis after `n` integrations with
  `p0 + n*dt*v0 + n*(n+1)/2*dt²*g` within 0.0001 world units for the fixture.

  | Tick | Live | Reason |
  | ---: | ---: | --- |
  | 0 | 0 | Reset before stepping |
  | 1 | 17 | Initial burst plus one regular birth |
  | 120 | 136 | One second of births |
  | 240 | 256 | Pool full, zero drops |
  | 241 | 240 | First 17 expire before one new birth |

  Separately stop at tick 120 and require zero live by tick 360. Exercise
  rate 7 with zero burst for 120 ticks and expect 7 births. With capacity 8,
  burst 8 and rate 120, expect one drop on tick 1 and no backlog.
- [x] **GP10.2 · Level and handoff.** Add `level/particles.level` with a
  camera, dish, wax, wick and a single flame on a bare slate surface.
  Check existing levels, duplicate IDs, malformed fields, overflow before
  narrowing and excessive aggregate capacity. Fail a later Actor factory and
  verify reverse rollback leaves zero sources. Move the emitter and verify
  earlier particles stay on their original trajectories. Publish 1,000 ticks
  without draining and retain only the latest pending update per emitter.
  Test empty replacement, destroy/recreate, stale updates and unload while
  an older immutable snapshot is held.
- [x] **GP10.3 · Rendering.** Confirm depth-only sampling, HDR load and the
  graph order in the [design](../../docs/gameplay/.plan/GP10.md#rendering).
  Validate the shader pair for both APIs. Two visible emitters share one
  draw and one upload of `32 * instance_count` bytes. Check culling, empty
  visibility, failed uploads, repeated preparation, a recycled frame slot,
  resize and teardown. No stale draw, early free or new validation error.
- [x] **GP10.4 · Live proof.** Implement the controls and checks below.
  Record matched frames, counts and limitations in the execution
  journal before marking the [roadmap](../../docs/gameplay/TODO.md#gp10--3d-particle-system)
  complete. A performance target remains open until a baseline exists.

## Focused validation

Start with Level 2 for the simulator. Use Level 4 for the shared level and
frame contracts, including a full build and the affected consumer tests.
Run sequential builds via `tools/kp.ps1` where supported. Preview each
focused selection with `ctest --test-dir build -C Debug -N -R <pattern>`
and confirm names and counts before running it with `--output-on-failure`.

| Stage | Build targets and direct checks |
| --- | --- |
| GP10.1 | `GameplayUnitTest` with new simulator cases and `GameplayWorldTest` lifecycle cases |
| GP10.2 | `AssetUnitTest` for `LevelLoaderTest`, `RuntimeLevelTest`, `RuntimeStartupTest`, `GameplayUnitTest` and `RenderPassScheduleTest` for source lifetimes |
| GP10.3 | `RenderPipelineTest`, `RenderGraphTest` and `RenderSystemTest` for pass contracts, graph compatibility, read-only storage, recording and frame reuse |
| GP10.4 | `GameplayCommandProviderTest`, `RenderSystemTest` for `ShaderLabMetrics`, [MCP profile tests](../../mcp/test_render_capabilities.py) and rebuilt `KimPeanutEngine` |

### Replay and visual checks

1. Reuse the [Game-lane command provider](../../engine/runtime/gameplay_command/gameplay_commands.commands.h)
   for a bounded restart-and-hold request by Actor ID and generation.
   Hold tick 0 immediately or pause after reaching a requested tick through
   ordinary Gameplay steps. Return the restart sequence and expose the held
   tick and live count. Reject stale handles. Avoid blocking either thread.
2. Add a `particles` [MCP recipe](../../mcp/command_catalog.json) for the
   new fixture and root. Expose pass execution, restart sequence and tick
   for the single emitter, instance count and draws through
   [submitted frame observations](../../engine/runtime/render/shader_lab/render_capabilities.cpp).
   Follow [Shader Lab](../../docs/render/AGENTS.md#shader-lab-workflow).
   Discover profiles first, then launch Debug scene3d on the Default desktop
   through MCP. Require Vulkan validation enabled. Check `render_check.verified`
   on readiness and after warm-up with the live profile on each API.
3. Match both restart sequence and tick in a submitted frame. Capture scene color
   at ticks 0 and 120 with the same camera, exposure and viewport. Repeat
   tick 120 after restart. For a depth control, move the emitter behind
   the wax body and restart it. Move back to the wick and replay. Compare
   against tick 0. Proposed 8-bit tolerances are ≤1 code change per channel
   when hidden or replayed, and ≥10 red codes of gain at the visible center.
   Verify both APIs independently, then
   compare orientation, footprint and occlusion across them.
4. Repeat after resize, then use the separate particle dungeon and move
   the camera. Verify 1,000 point lights and the original directional light
   remain admitted. Preserve uniquely named PNGs under
   `save/screenshots/validation/`. Test teardown with work in flight.

### Cost and next decision

The candle acceptance experiment compares the original grouped flame meshes
with the particle dungeon on the same raster root. Hold lighting, camera,
TAA, viewport and GPU mode fixed. Measure three 300-observation windows
per arm, alternating order. Separately evaluate placement, a live five-second
motion trace, the shader controls and exact replay with the
[candle sessions](../../tools/validation/shader_lab/README.md#candle-sessions).

### Future generic sprite stress experiment

Rebuild RelWithDebInfo. Compare an empty control, 1,024 and 16,384 live
sprites at 1080p. Change projected size separately at fixed count to isolate
overdraw. Use three matched 300-frame windows after residency and population
settle, with no concurrent build or test. Record revision and tree state,
hardware, API, validation, fixture, seed, camera, resolution, actual RT mode,
warm-up and sample windows. Report p50/p95 simulation, snapshot, upload,
GPU pass and total frame times alongside bytes, draws, drops and memory.
Report unavailable timings explicitly. Use measured bottlenecks to choose
the [next experiment](../../docs/gameplay/.plan/GP10.md#what-comes-next).
