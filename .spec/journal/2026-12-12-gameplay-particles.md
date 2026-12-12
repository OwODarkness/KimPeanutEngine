# GP10 — Candle particles and Shader Lab

[Design](../../docs/gameplay/.plan/GP10.md) · [Spec](../specs/gameplay-particles.md) ·
[Repeatable sessions](../../tools/validation/shader_lab/README.md#candle-sessions)

## Implementation and ownership

The single candle came first. The separate dungeon replaces static flame
groups with grouped wicks and 1,000 independently seeded CPU emitters.
The original level stays available as the mesh control. All original
lights remain. No particle shadow draws or flickering point lights were added.

- Extended `asset/level.h`, `level_loader.cpp` and `level/level_instance.*` to
  reuse the V1 parser, preflight and transactional factory lifetime. A local
  factory guard releases the Actor if initialization throws before handoff.
- Extended Gameplay Actor and World, Runtime context and gameplay commands.
  `gameplay/component/particle_simulation.*`, `particle_emitter_component.*`
  and `gameplay/factory/particle_emitter_actor_factory.*` own fixed-tick
  simulation, seed, lifetime, hard removal, drain and restart controls.
  `gameplay_clock.h` shares the 120 Hz constant with `engine.h`.
- Compared mesh and light registration. A mesh proxy would require material
  resolution and a persistent mesh per emitter. `render/particle_source*.h`
  and `particle_source_registry.cpp` keep the newest immutable packet for
  each generation. The scene coordinator takes references for one frame.
  Teardown can invalidate a handle while an earlier snapshot remains valid.
- Extended `render_pass_declaration.*`, `render_system.h`, `deferred_renderer.*`
  and `passes/particle_pass.*`. The pass reuses transparent HDR load and
  opaque depth input, owns the quad and pipeline and uses existing
  frame-slot storage. A signed size selects the candle shader variant
  in a 32-byte instance. Graphics interfaces and backend ownership stay
  unchanged. Cleanup follows existing renderer retirement.
- Added `asset/shader/particles.*`, particle roots and raster fragment,
  both particle levels, generated models under `asset/model/particles`,
  generator scripts under `tools/validation/many_lights` and asset ignore
  exceptions. Shader Lab reuses this draw path on controlled textures.
- Updated `shader_lab/shader_unit_cases.*`, `render_capabilities.cpp`,
  the render command allowlist, MCP profiles, gameplay and render command
  snapshots, CMake targets, focused C++ tests and Shader Lab Python tools.
  The Windows session driver uses a fresh checkout MCP server to discover
  new profile enums without depending on an already running server's schema.

## Validation

Level 4 covered shared level and frame contracts. Builds were sequential.
The initial Debug link encountered a locked editor (LNK1168). An alternate
validation executable allowed early checks without closing another session.
A later MSVC C1041 identified contention on `Render.pdb`. Waiting for the
other host build and using `/FS` resolved it. Both standard editor targets
were rebuilt successfully for the final checks.

```powershell
cmake --build build --config Debug --target KimPeanutEngine GameplayUnitTest AssetUnitTest RuntimeLevelTest RuntimeStartupTest GameplayCommandProviderTest RenderPassScheduleTest RenderPipelineTest RenderSystemTest RenderGraphTest KimPeanutPipeline -- /m:1 /v:minimal
cmake --build build --config Debug --target RenderCommandProviderTest -- /m:1 /v:minimal
cmake --build build --config RelWithDebInfo --target KimPeanutEngine -- /m:1 /v:minimal
.venv/Scripts/python.exe tools/command/generate_catalog.py --check
.venv/Scripts/python.exe -B -m unittest discover -s mcp -p test_render_capabilities.py
.venv/Scripts/python.exe -B tools/validation/many_lights/prepare_candle.py --check
.venv/Scripts/python.exe -B tools/validation/many_lights/prepare_particle_dungeon.py --check
python -B -m unittest discover -s tools/validation/shader_lab -p 'particle*_test.py'
```

- Previewed each selection with `ctest --test-dir build -C Debug -N -R $pattern`
  before running with `-R $pattern --output-on-failure`. The initial 111
  tests exercised level loading, Runtime startup and rollback, Gameplay,
  commands, pipeline composition, graph compatibility, storage, recording
  and renderer lifecycle. 110 passed, including the graph variant corpus.
  `LevelLoaderTest.LoadsCheckedInGameplayLevelFixtures` failed because
  `pbr_showcase.level` needs `model/rock1-bl/rock2`, absent from the archive.
  This is documented independently in [project status](../../docs/status.md).
- The later 43 particle, graph and command checks passed. The final
  24-case selection covering motion, Shader Lab, pass, registry and
  pipeline controls passed. These selections overlap.
- Both fixture checks, catalog verification (105 commands), 10 MCP checks
  and 13 Python controls passed. Both shaders passed `glslangValidator`
  and `spirv-val` for Vulkan 1.0 and OpenGL 4.5.
- Ran `tools/agent/placement.ps1 -Paths $paths` with the emitter factory,
  simulation, registry, record pass and capability names during placement
  and final review. Structural checks and scoped `git diff --check` passed.

## Placement and animation

Debug MCP sessions verified the Default desktop and the requested profiles
at readiness and after warm-up. `gp10-vk8` and `gp10-gl8` ran the five
9×9 GPU controls successfully. Neither backend showed a changed RGB pixel
in the tick-120 repeat or in the hidden-versus-off comparison. The 1275×724
scene had 30 instances, 960 storage bytes and one draw at tick 120. The
wick centerline distance was 0.00405 world units. Both image sets passed
the placement, blue base, color and taper controls. Moving the emitter
back and resizing the window preserved rendering. Debug Vulkan reported
no validation errors. Existing warnings include a G-buffer vertex output
at location 7 and transitional direct OBJ loading.

The initial soft sprite lacked a distinct flame base. Replaced its radial
profile with a shell cross section for candles, a dim core around the wick,
a blue outer edge, a warm body and an age-dependent tip. Independent seeds
vary sway, brightness, width and draft. The dungeon also varies initial
lift, energy and color. A fixed pose can still look plausible at the wrong
tempo, so the session also samples the submitted trail before any holds.

| Debug diagnostic over five seconds | Vulkan original tempo | Vulkan slower | OpenGL slower |
| --- | ---: | ---: | ---: |
| Submitted observations | 105 | 106 | 107 |
| P95 tip speed in heights per simulation second | 1.638 | 0.542 | 0.476 |
| P95 relative emission rate per simulation second | 1.469 | 0.248 | 0.248 |
| P95 relative width rate per simulation second | 1.069 | 0.211 | 0.215 |
| Lateral reversals per simulation second | 2.45 | 0.91 | 0.69 |

The original `gp10-speedbase` triggered fast tip and rapid flicker.
Both slower runs met the quiet-candle controls. These values describe
the particle trail, with a red-channel emission proxy. They are artistic
limits, separate from rendered brightness and GPU speed. The camera move
in `gp10-hall4` changed 27,480 submitted instances to 12,510 with a single
draw in both views. Debug yielded only 27 dungeon observations, so that
motion window was inconclusive.

## Flame mesh and particle measurements

Vulkan on an NVIDIA GeForce RTX 4070 Laptop GPU, driver 617.42, Windows
Default desktop. Rebuilt RelWithDebInfo with normal release validation
settings. The source revision was `4b7da578` with the particle work and
unrelated edits in the shared checkout. The session records the executable
SHA-256 and Git status. The comparator requires matching binaries and keeps
untracked notes and validation scripts separate from execution inputs.

The `crypt_view` camera used (0, 1.68, 11.9), pitch 0°, yaw −90°, vertical
FOV 59° and 1275×724 pixels. Both levels used the same particle dungeon root,
Many Lights, 1,001 admitted lights, zero omissions, TAA with 0.8 history scale,
deferred raster and no path tracing or ray-query shadows. The control kept
the original grouped meshes and an idle particle pass. The new level used
wick geometry and seeds 1–1000. Changes in geometry and materials are part
of this comparison.

Used `particle_session.py --mesh --samples 300` and `--dungeon --samples 300`
with unique tags, no simultaneous builds or tests. Each window started
at least 120 graph frames after population and texture residency settled.
Each row represents a distinct submitted graph. Polling can skip frames.
CPU observations can lead GPU results. Total frame time includes pacing.
Game tick work includes other Gameplay tasks. Timed GPU scope sums exclude
unmeasured work. The original fast-motion pilot is separate from the final
measurements. Discarded the fourth particle run after a camera change.

### Results

The final slower motion has one matched pair, `gp10-mesh5` and
`gp10-fire5`, submitted graph frames 25863–26461 and 3636–4232 respectively.
Both reported 23,767,728 resident texture bytes. The mesh profile verified
at readiness. The particle profile verified after warm-up. The matching
executable SHA-256 was
`0e8c0a2e4f974c420a7bfa06d526d33f32c75f0d3ef8c82cacb8d563997c95ba`.
The local report is `save/validation/shader_lab/gp10-summary5.json`.

| Metric in ms | Mesh p50 | Particle p50 | Mesh p95 | Particle p95 |
| --- | ---: | ---: | ---: | ---: |
| Total frame | 9.435 | 9.539 | 10.094 | 20.031 |
| Game tick work | 2.752 | 3.398 | 4.716 | 8.913 |
| Render CPU | 3.859 | 4.296 | 7.038 | 11.105 |
| Timed GPU graph | 2.980 | 2.867 | 3.117 | 4.073 |
| G-buffer GPU | 0.641 | 0.577 | 0.671 | 0.782 |
| Lighting GPU | 1.866 | 1.697 | 1.943 | 2.284 |
| Particle pass GPU | 0.001 | 0.100 | 0.001 | 0.551 |
| Particle pass CPU recording | 0.009 | 0.337 | 0.025 | 0.837 |

The mesh control submitted 285 G-buffer draws. The animated scene submitted
283 plus one particle draw. Of 30,000 live sprites the median submission
contained 27,480 (879,360 storage bytes). The new pass had modest GPU cost.
Other pass timings varied more than the difference between GPU medians.
The large frame-time tail needs investigation. The representative candle
met the motion rate controls, but tick progress was only 0.75 simulation
seconds per elapsed second in this window. Do not infer a fixed frame-rate
penalty or attribute this to a particular thread from these polls.

The earlier faster animation had three 300-observation runs per arm in
order mesh–particle, particle–mesh, mesh–particle. Graph windows were
359–953, 453–1047, 422–1016 for mesh and 377–953, 454–1050, 1729–2326
for particles. Medians of run p50s were 9.459 vs 9.548 ms total frame
and 2.792 vs 2.920 ms timed GPU graph. Medians of run p95 frame times
were 10.237 vs 17.867 ms. These precede the motion telemetry and final
retuning. The results support retaining mesh flames for static scenes.

The next particle repeat exceeded 150 seconds while loading assets.
The last readiness snapshot had 38 operations active. The log reported
a dependency error on `roof.obj` at timeout. The asset exists and earlier
sessions loaded it successfully. The cause is unresolved. Excluded the
incomplete run and its unpaired mesh control. The additional generic
1080p sprite stress matrix and isolated CPU simulation timings remain open.
Future optimization should first profile per-tick packet allocation and
publication and compare reducing distant candle detail. Particle shadows
remain deferred.
