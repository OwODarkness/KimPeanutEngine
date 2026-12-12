# KimPeanutEngine MCP bridge

This directory contains a local MCP server that gives an agent typed tools for
the running KimPeanutEngine. The server uses MCP stdio for the host connection
and the engine's existing loopback JSON-lines endpoint for live commands.

## Install

From the repository root, create the local environment and install the SDK:

```powershell
python -m venv .venv
.venv\Scripts\python.exe -m pip install -r mcp/requirements.txt
```

Python 3.10 or newer is required. The MCP SDK is intentionally not vendored.
The root `mcp.json` launches `mcp/run-server.bat`, which always uses this
repository-local interpreter.

## Configure an MCP host

Use the root [`mcp.json`](../mcp.json) as a starting point. The portable launch
command is:

```text
mcp/run-server.bat
```

The MCP server does not start the engine during import. The agent chooses one
of these explicit workflows:

1. Call `launch_engine(mode="scene3d")` to start
   `build/Debug/KimPeanutEngine.exe` with Vulkan,
   `level/sponza.level`, and port `37373`. It returns the process ID and
   `startup_state="starting"` as soon as the process is created. Select another
   registered application id such as `audio-player`, `tts`, `live2d-viewer`,
   `terrain-viewer`, `panel-viewer`, or `signal-lab` with the `mode` argument.
   The scene3d mode defaults to `level/sponza.level`; the
   `startup_level` option is scene3d-only and is omitted for standalone modes.
   `launch_engine()` returns promptly. Use `engine_startup_status()` to inspect
   the current startup phase and asset operation counts while it loads. Call
   `wait_engine_ready()` only when a consumer needs the first completed frame;
   it defaults to a five-second poll. Repeat it to continue waiting while the
   engine is still progressing. A startup/protocol failure returns the current
   process status immediately, and a timeout leaves a still-running process
   available for another poll or stop. `connect_engine()` also returns without
   waiting for a frame by default. The transport answers this and other
   read-only bootstrap queries on its worker; command handlers remain on
   `Engine::GameTick`. Pass `wait_for_ready=True` to make `launch_engine` block
   for readiness. Use that explicit option only when blocking launch is needed.
   The default `build_configuration="Debug"` is for development and
   correctness checks. Select `"RelWithDebInfo"` for performance measurements
   or when showing the engine to a user. The launch result includes stdout and
   stderr log paths; startup errors include those paths as well.
2. Call `restart_engine()` to stop and relaunch an engine previously started
   by this MCP server with the same mode and other launch settings.
3. Call `stop_engine()` to shut down an MCP-launched engine. The tool does not
   stop an engine attached through `connect_engine()`.
4. Call `connect_engine()` when the user already started the EXE with
   `--agent-port 37373` or through `run-performance-profile.bat`; it does not
   wait for a completed frame by default. Externally launched engines must be
   restarted or stopped by their owner.

The scene3d default uses `level/sponza.level`, which is present in the current
archive. Do not use the older `level/performance_profile.level` default: it
references a Stanford bunny model that is absent from the current archive and
causes startup to exit before opening the agent port.

## Render profiles

The [command catalog](command_catalog.json) supplies the offline profile
list, the enum in the MCP launch schema and the expected feature states.
Restart the MCP server after updating this catalog or its tools.
`engine_status()` lists the names even when disconnected. Query one recipe
with `render_capabilities(profile="path_tracing")` or all of them with
`render_capabilities()`. Profiles describe supported launch configurations.
Hardware support and frame activity require a live check.

```text
render_capabilities()
launch_engine(render_profile="rtgi", startup_level="level/candle_dungeon.level")
engine_startup_status()
wait_engine_ready()
render_capabilities(live=True, profile="rtgi")
```

`launch_engine` keeps its defaults when `render_profile` is omitted. For
explicit scene3d profiles, typed options select the API and fixture. A
conflicting pipeline or ray flag in `extra_args` fails before launch.
Water and transparency recipes provide their own default scenes.

Read `ready` for process readiness and `render_check.verified` for the
requested profile. At startup Aurora GI can temporarily use screen probes. A
fallback, missing frame, unknown required state, wrong root or incompatible
binary returns an error. Recheck the running process after warm-up with
`render_capabilities(live=True)`. On external sessions supply `profile` to
compare. Without an expectation, `verified` is null.

Live evidence comes from `render.lab.describe` at `data.lab.capabilities`.
Each feature records `active` (true, false or null for unknown) and a reason.
Aurora GI (`rtgi`) needs effective mode 3, active world tracing and an executed
world query. Use `world_initialized` and `world_dirty` to inspect probe warm-up.
Feature names and tool keys are independent of development milestones.
Existing asset paths stay compatible with scene references and scripts.
Ray-query shadows and progressive path tracing are independent signals.

For particles, start with `launch_engine(render_profile="particles")` on
Vulkan or OpenGL. Run `render.lab.run` with `{"case_id":"particles.candle"}`
and poll `render.lab.report` with the returned experiment ID. Inspect
`features.particles` for live, submitted and culled counts, uploaded bytes,
draws, CPU recording and available GPU timing. For one emitter, match
`particle_sequence` and `particle_tick` with `actor.particle.restart` before
capturing a held image. Supply actor `id`, `generation` and optional `hold_tick`
(0–3600). Omitting the tick restarts normal motion.

The `candle_dungeon_particles` Vulkan profile uses the many-light dungeon
with independent wick emitters. Override `startup_level="level/candle_dungeon.level"`
to measure static mesh flames on the same graph. Use the
[Shader Lab candle sessions](../tools/validation/shader_lab/README.md#candle-sessions)
for motion, placement, replay and cost comparisons.

For dense direct lighting use `many_lights` (raster shadows) or
`many_lights_rt` (point ray queries) on Vulkan. Both open Candle Dungeon.
Compare with `raster` or `ray_query_shadows` on the same level. Check
`features.many_lights` after warm-up. Only a submitted frame with the
sampling variant and a dense grid reports active. A sparse scene can
correctly fail this profile check while rendering exactly.

Both sampled profiles use 128 px tiles and a limit of 1,024 local lights
per cell. The deferred defaults are 64 px and 128 lights. To measure
sampling alone, match `cluster_tile_size` and `cluster_max_lights` in
both roots. Measure CPU assignment on a moving camera and check
`cluster_assignment_reused` separately. A still camera can reuse the
entire packed grid.

The [Candle Dungeon generator](../tools/validation/many_lights/prepare_dungeon.py)
owns the scene and its procedural PBR maps. From the repo root run
`python -B tools/validation/many_lights/prepare_dungeon.py --check --surfaces --json`
with NumPy and Pillow to identify the inputs to a Shader Lab comparison.
Match the camera and light records (`rig_sha256`), models, materials and level
(`scene_sha256`), and decoded maps (`texels_sha256`) before comparing two
lighting paths. Omitting `--surfaces` checks map presence only and leaves
`texels_sha256` null. Omit `--check` to regenerate the specified assets.

For the original `crypt_view` pose, capture `scene_color` with matched
resolution, TAA state, shadow mode and settled residency. Run
`python tools/validation/many_lights/compare_dungeon.py exact.png sampled.png --crypt-view --max-p95 8`.
This checks the frame, chandelier, pier, gate, floor and candle group in
8-bit RGB codes. Omit `--crypt-view` for other poses. The tool measures
one pair of images. Motion validation needs frame-matched sequences.

The `raster/lighting` parameter `many_lights` selects exact (0), sampled (1)
or diagnostic (2). With TAA disabled, sampling uses a fixed phase. For
the diagnostic view use TAA off and capture `scene_color`. Green denotes
exact shading, blue a dense cell, cyan a slice, red full-list recovery
and black the background. This view shows which receivers use each path.
`dense_clusters` and `slice_clusters` count grid cells, including hidden
cells. `candidates` and `samples` are per-dense-pixel budgets. Fallback
codes are 0 for none, 1 for unsupported, 2 for rejected grid, 3 for missing
pipeline and 4 for storage recovery.

A pass executing does not establish image quality or convergence. For
quality and timing follow the [Shader Lab workflow](../docs/render/AGENTS.md#shader-lab-workflow).

## Agent workflow

```text
launch_engine()
stats()
gpu_stats()
cpu_stats()
capture_screenshot(view="scene_color")
capture_screenshot(view="world_normal")
capture_screenshot(view="linear_depth")
```

`search_engine_commands()` and `describe_catalog_command()` read the generated
native command catalog without connecting to Runtime. The catalog resource is
`kimpeanut://engine-commands`; its `coverage.status` and `unresolved_sites`
show whether migration is complete. Static declarations describe possible
commands, not proof of live registration. `list_engine_commands()` remains the
live source for descriptors actually registered by the active mode. Use those
descriptors to confirm availability and construct scalar arguments; availability can differ by mode. The
typed stats tools return the engine's `kimpeanut.profiler.v1` data. The capture
tool accepts a view string and lets the Runtime's current schema validate it,
then waits for its asynchronous request and returns the terminal result with
`data.output_path`.

Use `search_engine_commands(module="render")` to constrain offline discovery to
one owner shard. `launch_engine` returns promptly with `process_id` and
`startup_state`; `wait_engine_ready` reports `ready_frame` and
`ready_after_seconds` when available. Its default connection and first-frame
polls are five seconds each. Increase those bounds only when the caller
explicitly needs to wait longer; a timed-out wait does not terminate a
still-running process. Unsupported or failed startup queries return immediately
with the current engine process status.

Read the [`command_catalog.json`](command_catalog.json) resource for the
transport contract, launch defaults, supported workflows, and safety rules.
Its tool list describes bridge operations; [`command/index.json`](command/index.json)
indexes offline static metadata shards in the same directory, while
`list_engine_commands` describes the connected Runtime session.

## Safety and ownership

- The Python bridge connects only to loopback addresses.
- Engine processes are launched with an argument list and `shell=False`.
- `stop_engine()` terminates only a process started by this MCP server.
- `restart_engine()` reuses the previous `launch_engine()` settings and only
  operates on a process launched by this MCP server.
- `disconnect_engine()` leaves an externally started engine untouched.
- Screenshot paths are restricted to `save/screenshots/validation/` and PNG.
- Engine command permissions and thread dispatch remain owned by C++ Runtime.

## Native commands

Native command discovery uses `search_engine_commands` and
`describe_catalog_command` without launching the engine. The generated catalog
covers all 80 current native definitions and reports source owners and attachment
conditions; it is not a promise that every provider is attached in one mode.

Canonical names follow `domain.feature.operation`. The typed stats tools invoke
`stats.cpu`, `stats.gpu` and `stats`. `capture_screenshot` sends rendered/diagnostic
views to `render.screenshot`; `view="engine_window"` sends `window.screenshot`
without a view argument. Old native names are removed; see the
[complete migration map](../docs/command/.plan/C9-naming.md).

## Local checks

Use the repository-local interpreter for checks so the installed MCP SDK is
available:

```powershell
.venv\Scripts\python.exe -m unittest discover -s mcp -p "test_*.py"
.venv\Scripts\python.exe -m py_compile mcp/engine_bridge.py mcp/server.py mcp/command_catalog.py mcp/render_capabilities.py
```

## Graph-native inspection

Discover `render.graph.*` through `search_engine_commands(query="render.graph")`
and `describe_catalog_command`; the static Render shard contains six graph
inspection definitions. No engine launch or runtime command list is needed for
discovery. For live values, call `execute_engine_command`:

```json
{"command":"render.graph.snapshot","arguments":{"limit":32}}
```

Use `data.graph.snapshot_token` with `render.graph.pass`, `.resource`, `.explain`
and `.diff`. Tokens retain one frame/catalog and expire after eight newer pins;
pages contain at most 64 entries. `snapshot` also accepts `kind="last_failure"`
so recovery does not erase the failing frame. `snapshot` with `pass_id` and an
`outcome` (default `executed`) pins that instance's last matching observation,
even after a one-frame pass becomes inactive. The automatic archive is bounded
to 256 instance/outcome pairs; missing/evicted matches fail explicitly.
`.capabilities` describes budgets
and unavailable future authoring capabilities. GPU results identify their original
CPU frame, graph generation and submission; null plus availability is not zero.
New pass instances and declared custom metrics appear through the same catalog.
See [RG2 interface and limits](../docs/render/render_graph/.plan/RG2.md#implemented-interface--2026-11-29).


### Selected modular render pipelines (RG3.5)

Scene3d defaults to `pipeline/scene3d.renderpipeline`. Select an explicit root with
`launch_engine(..., extra_args=["--render-pipeline", "pipeline/raster.renderpipeline"])`
or `pipeline/path_tracing.renderpipeline`. Use Debug with Vulkan validation for
correctness, and a rebuilt RelWithDebInfo executable for performance/showing the
engine. Invalid selections fail; they do not fall back to the packaged default.

Run `KimPeanutPipeline` offline against the selected source before startup; see
[declaration usage](../docs/render/render_graph/declarations.md). The CPU report
contains the immutable source manifest. The existing canonical
`render.graph.snapshot` command exposes qualified instance IDs, leaf source
pointers/revisions, instantiation chains, connection/parameter origins, selected
root and renderer context. Metrics follow new fragment instances automatically.
No new native command or generated command-catalog entry is needed for these
fields. RG3.5 activates edits on startup; live candidate activation remains RG4.

### Offline agent workflow (RG3.6)

Build `KimPeanutPipeline`. `pipeline_describe(component="raster/taa",
root="raster.renderpipeline", context="taa-experiment")` locates the owner,
interface, effective origins, known consumers and `base_revision` without starting
the engine. Pass that revision as `expected_revision` to `pipeline_validate`, then
poll `pipeline_status(ticket)`. Instance/source overlays stay in generated
workspace records. `graph_valid` certifies the selected CPU snapshot only.

`pipeline_workflow(operation, request)` exposes catalog/index/consumers/impact,
recipes and discard. `pipeline_test_recipe` checks pinned CPU recipe inputs;
GPU trials report `blocked_rg4_transaction`. The helper remains warm across
edits and has bounded requests/timeouts. New typed tools appear after the MCP
server reloads; existing `execute_engine_command` can call the rebuilt engine's
ten `render.pipeline.*` commands using their `request_json` argument.
See [workflow contract](../docs/render/render_graph/agent_workflow.md).

Targeted checks:

```powershell
.venv/Scripts/python.exe -m unittest discover -s mcp -p test_pipeline_workflow.py -v
.venv/Scripts/python.exe -m unittest discover -s mcp -p test_command_catalog.py -v
```

# Live pipeline transactions

`pipeline_runtime(operation, request)` uses the running engine's native Render
commands. Run `describe` and `validate` through this live route to obtain a local
ticket; the offline helper's tickets remain CPU-only. Query runtime `status` for
the renderer context and expected active identities, then queue `activate`,
bounded `test`, or `rollback`. Poll candidate status to observe acceptance,
restoration and serial-safe retirement. See
[the transaction guide](../docs/render/render_graph/activation.md).
