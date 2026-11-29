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
.venv\Scripts\python.exe -m py_compile mcp/engine_bridge.py mcp/server.py mcp/command_catalog.py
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
