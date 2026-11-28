# Command MCP alignment

## Objective and placement

Expose the Runtime command system faithfully through the MCP bridge so agents
can discover live commands and schemas instead of relying on a stale MCP-side
catalog.

- **Operation and acceptance:** serialize the live `CommandDesc` metadata for
  agent discovery; MCP command listing/description returns it, and Runtime
  validates submitted calls using its own schemas and policy.
- **Candidates inspected:** `CommandRegistry::List()` owns live descriptors;
  `CommandAgentEndpoint::HandleJsonLine()` owns JSON adaptation;
  `mcp/engine_bridge.py` and `mcp/server.py` own stdio-to-loopback adaptation.
- **Placement and reason:** extended `CommandAgentEndpoint` for descriptor
  serialization, reused the registry as source of truth, and kept MCP helpers
  in the Python bridge. No command policy or provider state moves to Python.
- **Consumers, ownership/lifetime, validation:** MCP command discovery,
  generic execute, request poll/cancel, and screenshot helper consume the
  current endpoint. No new runtime dependency or resource lifetime was added.

## Changes

`list` now includes category, execution lane, flags, and argument schema
including type, required/default information, and enum values. MCP command
description selects from this live list. The hard-coded screenshot-view enum
was removed so the Runtime schema validates current values. A cancellation
tool exposes the already-supported transport operation. MCP catalog version 2
describes bridge workflows rather than duplicating Runtime command inventory.

## Evidence

The bridge now exposes the owned-process lifecycle: `launch_engine()` starts,
`restart_engine()` relaunches with the same settings, and `stop_engine()` shuts
down only processes launched by this bridge. Restart rejects externally
connected sessions. Codex's user MCP config is installed with a 15-second
server startup timeout and a 180-second tool timeout for first-frame readiness.
`launch_engine(mode=...)` now selects a registered Runtime application id;
restart preserves it. The default startup level applies only to `scene3d`,
since standalone modes reject `--startup-level`.

- `cmake --build build --config Debug --target RuntimeCommand -- /m:1` — passed.
- `.venv/Scripts/python.exe -m py_compile mcp/engine_bridge.py mcp/server.py` — passed.
- Current follow-up syntax/catalog checks pass; full MCP handshake and engine
  GUI lifecycle were not verified in this turn.
- `git diff --check` — passed; Git reported line-ending normalization warnings.
- `tools/agent/placement.ps1` final review — structural checks passed.
- MCP integration tests and live engine launch were not run. The standalone
  Python test's catalog-version expectation was updated to 2.

## Startup correction and workflow follow-up

- The first MCP launch failure was caused by a stale default fixture:
  `level/performance_profile.level` requested `model/bunny/stanford-bunny`,
  which is absent from the current archive. The live archive includes the
  Sponza model products used by `level/sponza.level`; the MCP default was changed
  to that checked-in fixture.
- Launch configuration now selects `Debug` by default for development and
  correctness work, while `RelWithDebInfo` is available for performance
  measurements or a user demo. The selected app `mode` remains independent of
  the build configuration, and restart preserves both.
- Each launched engine writes stdout/stderr to uniquely named files under
  `save/logs/`. Launch results return both paths, and exit, port timeout, and
  first-frame timeout errors include them so a failed MCP call exposes the
  engine-side cause directly. Existing command ownership remains in Runtime;
  the bridge owns only process launch configuration, transport and diagnostics.
- A RelWithDebInfo Vulkan `scene3d` process was launched with
  `level/sponza.level` on port 37373 and published completed frames. It was
  launched through a temporary bridge instance, so a newly initialized MCP
  server should use `connect_engine()` to attach; only that same MCP instance
  can stop/restart processes it launched. Foreground/desktop visibility was
  not verified because the computer-use approval check rejected inspection.
- Final targeted checks: Python syntax compilation, JSON parsing, and
  `git diff --check`; no engine build or test suite was run for this bridge/docs
  change.

## Agent interface preference

- The project guide still prescribed opening raw JSON-lines sockets for runtime
  rendering checks and audio playback even though the MCP server exposed those
  operations. Updated `AGENTS.md`, `mcp/AGENTS.md`, and command usage guidance
  to make MCP the normal agent interface. Raw IPC is now documented as a
  fallback only when MCP tools are unavailable, lack a required operation, or
  the transport itself is being debugged.
- Ownership remains unchanged: MCP is the agent-facing adapter and Runtime's
  `CommandAgentEndpoint` remains the command/validation owner; Python continues
  using loopback IPC internally. Performance/user demos select RelWithDebInfo,
  while development/correctness launches remain Debug.
- In this conversation's tool inventory, the KimPeanutEngine MCP tools were not
  registered, so this turn could not exercise the new preferred path. The
  repository's MCP host configuration is installed; reload/open a host session
  that exposes it to use the tools. The in-repo workflow now states the fallback
  reason explicitly instead of silently switching to raw IPC.
