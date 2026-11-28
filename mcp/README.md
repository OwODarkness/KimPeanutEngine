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
   `level/sponza.level`, and port `37373`. Select another
   registered application id such as `audio-player`, `tts`, `live2d-viewer`,
   `terrain-viewer`, `panel-viewer`, or `signal-lab` with the `mode` argument.
   The scene3d mode defaults to `level/sponza.level`; the
   `startup_level` option is scene3d-only and is omitted for standalone modes.
   It waits for the first completed frame; the port timeout and
   level-readiness timeout are separate and configurable.
   The default `build_configuration="Debug"` is for development and
   correctness checks. Select `"RelWithDebInfo"` for performance measurements
   or when showing the engine to a user. The launch result includes stdout and
   stderr log paths; startup errors include those paths as well.
2. Call `restart_engine()` to stop and relaunch an engine previously started
   by this MCP server with the same mode and other launch settings.
3. Call `stop_engine()` to shut down an MCP-launched engine. The tool does not
   stop an engine attached through `connect_engine()`.
4. Call `connect_engine()` when the user already started the EXE with
   `--agent-port 37373` or through `run-performance-profile.bat`; it also waits
   for a completed frame by default. Externally launched engines must be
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

`launch_engine` reports `ready_frame` and `ready_after_seconds`. Its default
`connect_timeout_seconds` is 30 seconds for opening the port, while its
default `ready_timeout_seconds` is 120 seconds for level loading and the first
completed frame. Increase the latter for larger scenes.

Read the [`command_catalog.json`](command_catalog.json) resource for the
transport contract, launch defaults, supported workflows, and safety rules.
Its tool list describes bridge operations; `engine_commands.generated.json`
contains offline static metadata while `list_engine_commands` describes the
connected Runtime session.

## Safety and ownership

- The Python bridge connects only to loopback addresses.
- Engine processes are launched with an argument list and `shell=False`.
- `stop_engine()` terminates only a process started by this MCP server.
- `restart_engine()` reuses the previous `launch_engine()` settings and only
  operates on a process launched by this MCP server.
- `disconnect_engine()` leaves an externally started engine untouched.
- Screenshot paths are restricted to `save/screenshots/validation/` and PNG.
- Engine command permissions and thread dispatch remain owned by C++ Runtime.

## Local checks

```powershell
python -m unittest discover -s mcp -p "test_*.py"
python -m py_compile mcp/engine_bridge.py mcp/server.py
```
