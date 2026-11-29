# MCP bridge agent guide

The MCP bridge is a local integration adapter, not a second command system.

- Keep engine command names, argument types, status names, async behavior, and
  capture view names aligned with `docs/command/api.md` and the Runtime
  `CommandAgentEndpoint` contract.
- For agent work against a running engine, use the KimPeanutEngine MCP tools
  (`launch_engine`, `connect_engine`, command execution, stats and capture)
  before opening the raw loopback endpoint. Direct JSON-lines IPC is a fallback
  for unavailable MCP tools, uncovered operations, or transport debugging.
- Keep stdout reserved for MCP stdio protocol traffic. Use `logging` for
  diagnostics so they go to stderr.
- Do not access RenderSystem, RHI objects, or engine files directly from Python;
  use the loopback command endpoint.
- Keep the bridge loopback-only and use `subprocess.Popen(..., shell=False)`.
- Preserve process ownership: an attached engine must never be terminated by
  `stop_engine()`.
- Keep `launch_engine` and `restart_engine` nonblocking by default. `connect_engine`
  uses a short connection timeout and does not wait for a frame by default.
  Poll `engine_startup_status` for progress; use `wait_engine_ready` only when
  a completed frame is required. A missing, malformed, or failed
  startup response must return promptly with the current bridge process status,
  not retry until the full readiness timeout.
- Validate capture paths before sending them to the engine.
- Discover native definitions offline with `search_engine_commands` and
  `describe_catalog_command`. Use live listing only to inspect an installed set.
- Typed stats map to `stats.cpu`, `stats.gpu` and `stats`. Rendered captures use
  `render.screenshot`; the `engine_window` tool option routes to
  `window.screenshot` without a view argument. Do not restore removed native names.

Run the checks in `mcp/README.md` after changes.

Offline pipeline authoring uses `pipeline_workflow.py` to carry JSON to the
CPU-only `KimPeanutPipeline --serve` helper. It does not start the engine, inspect
backend state, or implement source parsing/compilation in Python. Keep its
request/result contract aligned with native `render.pipeline.*` commands.

Live `pipeline_runtime` requests use the engine bridge and the same native
workflow. CPU tickets are process-local: never forward an offline helper ticket
as a runtime activation certificate. GPU activation/test/rollback must carry
the explicit renderer context, expected active root and revision. Poll runtime
status for acceptance/restoration and keep GPU completion separate from submission.
