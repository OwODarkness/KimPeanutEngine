# Command Usage

Providers own their registration token and capture shared service state:

```cpp
auto registered = registry.Register({"engine.stats", "RuntimeStats", "Frame count",
    CommandCategory::Engine, CommandFlags::AgentAllowed, {},
    [stats = shared_stats](const CommandCall &, const CommandContext &)
    { return CommandResult{CommandStatus::Success, "", 0, {{"frame_count", stats->FrameCount()}}}; },
    CommandThread::Game});
provider.registration_ = std::move(registered.registration);
```

For agent use, execute a structured call and poll a `Pending` request ID.
The Editor CLI uses the same registry.

Press the grave key (`~`) to open or close the console. A fresh layout starts
with a floating window. Drag its title bar onto an unlocked tab strip to dock
it. Drag the Console tab into the body of a populated panel to float it again.
The workspace remembers your last placement.

In Scene Editor, choose **View → Fullscreen Viewport**, press **F11**, or
enter `editor.viewport.fullscreen enabled=true` in the CLI. Only the scene
image remains. Right-click still controls the camera. **Esc** or **F11**
restores the window and dock layout. The rendering profile stays unchanged.

Agents can call `editor.viewport.fullscreen` with `{"enabled":true}` or
`{"enabled":false}`. Poll the request, then check `editor.workspace.query`
for `workspace.fullscreen`. Before measuring, wait for `viewport_width` and
`viewport_height` in `stats` to settle and recheck the live render profile.
Use `window.screenshot` to verify the composited window.

When the console has focus, use **Tab** to cycle through **CLI**, **Shader Lab** and **Render Graph**.
**Shift+Tab** goes back. Clicking a tool works too. Switching tools keeps
your command draft.

- **Shader Lab** follows accepted experiments from agents, the CLI and other
  callers. Select a run to pin it, **Follow** to resume tracking the newest
  run, or **Copy JSON** to inspect the full report. The last 16 runs are
  available. Try `render.lab.run case_id=gi.compose.confidence` in the CLI.
- **Render Graph** ranks up to 32 passes from the published frame. **Hold**
  keeps one observation for inspection while rendering continues. Select a
  pass to see its resources and incoming dependencies. **Resume** returns
  to live frames.

Typing a nonempty command prefix shows live matches from the registry's trie,
including dotted names such as `render.graph.`. Press **Ctrl+Space** to fill a unique match
or click a suggestion to replace the current token.
Argument suggestions use the command schema. Up/Down browse history. At most
eight suggestions are displayed; keep typing to narrow larger match sets. The
input and suggestions sit above the scrolling command output.

```json
{"op":"execute","command":"render.screenshot","arguments":{"path":"save/screenshots/validation/agent-debug.png","view":"scene_color"}}
{"op":"poll","request_id":42}
```

Terminal success includes `data.output_path`. The caller owns timeouts and can
send `{"op":"cancel","request_id":42}`; cancellation cannot stop already
submitted subsystem work.

For the live Engine path, launch `KimPeanutEngine --agent-port 37373`, then
open a local TCP connection to `127.0.0.1:37373` and send the same JSON lines.
The port is disabled unless explicitly supplied; `KimPeanutCommand` remains a
separate harness and cannot capture the live Engine frame.

Choose a checked-in startup fixture without editing Bootstrap by adding the
launch-scoped selector, for example:

```powershell
KimPeanutEngine --graphics-api opengl `
  --startup-level level/spot_shadow_validation.level `
  --agent-port 37373
```

Use `--graphics-api vulkan` or `--graphics-api opengl` to select the backend
for a reproducible capture run. The default remains Vulkan.
Add `--disable-path-tracing` to keep Vulkan selected while using the raster
render path while ray-query shadows can remain active. Use
`--disable-ray-tracing` to disable path tracing and ray-query shadows together.

Once the live Engine is running, query performance from the same command
transport:

```json
{"op":"execute","command":"stats.gpu","arguments":{"json":true}}
{"op":"execute","command":"stats.cpu","arguments":{"json":true}}
{"op":"execute","command":"stats","arguments":{"json":true}}
```

From the Editor `~` console, the equivalent explicit text form is
`stats.gpu --json`, `stats.cpu --json`, or `stats --json`. The returned `data`
object uses the `kimpeanut.profiler.v1` schema.

Lua uses the same registry and result protocol on the Game/Lua thread:

```lua
local submitted = engine.command.execute("render.screenshot", {
  path = "save/screenshots/validation/lua-debug.png",
  view = "scene_color",
})

if submitted.status == "pending" then
  local finished = engine.command.poll(submitted.request_id)
  -- finished.status, finished.message, finished.data.output_path
end
```

`engine.command.list()` returns descriptors and schema metadata; `help(name)`
returns one descriptor. `execute` accepts boolean, integer, float, and string
Lua values only. It cannot bypass `LuaAllowed` or command capabilities.

## MCP host integration

For an MCP-capable agent, use the repository's [`mcp.json`](../../mcp.json)
configuration or launch [`mcp/server.py`](../../mcp/server.py) over stdio. The
server provides explicit tools for `launch_engine`, `connect_engine`,
`gpu_stats`, `cpu_stats`, `stats`, and `capture_screenshot`. It delegates to
the same live Runtime endpoint documented above; it does not duplicate command
handlers.

Agents should use these MCP tools as the normal engine interface. The bridge
uses loopback JSON-lines internally. Open that endpoint directly only when MCP
is unavailable, does not expose a required operation, or the transport itself
needs debugging.

The recommended workflow is:

```text
launch_engine()
stats()
capture_screenshot(view="world_normal")
capture_screenshot(view="linear_depth")
```

`world_normal` and `linear_depth` are the exact diagnostic view names. Capture
paths are restricted to `save/screenshots/validation/`.
