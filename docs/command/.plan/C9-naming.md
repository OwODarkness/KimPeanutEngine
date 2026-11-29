# C9 follow-up — Command Names and Domain-Owned Registration

- Status: implemented; scoped verification passed, 2026-11-29.
- Parent: [C9 design](C9.md), [command architecture](../architecture.md),
  [roadmap](../TODO.md#c9--macro-declared-commands-and-offline-catalog).
- Evidence: [investigation journal](../../../.spec/journal/2026-11-28-command-static-catalog.md).
- Execution: [spec](../../../.spec/specs/command-naming-ownership.md),
  [journal](../../../.spec/journal/2026-11-29-command-naming-ownership.md).
- Source baseline: `61f2991`, with pre-existing MCP/startup working-tree changes.

## Scope and acceptance

This map records the 48 applied canonical renames, 26 retained names and domain
registration owners for the 74 native definitions identified before migration.
The initial catalog contained 54 definitions; four legacy providers added Editor
Panel (3), Editor Workspace (8), Panel (3), and Terrain Viewer (6). All 74 now
use macro declarations and appear in generated offline metadata, with no
unresolved native registration sites in the source-shape audit.

This is a direct name migration: old native names return NotFound. No aliases
were added. Argument/result behavior is retained except that full-window capture
uses window.screenshot and render.screenshot excludes the engine_window view.
The existing MCP engine_window option routes to the Window command explicitly.

These are commands that can register under their providers' conditions, not 74
commands guaranteed to be installed in one running mode. The catalog's coverage
audit is a source-shape scan, not C++ reachability analysis. Runtime-created
plugin and Lua commands are outside this inventory. Terrain node-type identifiers
such as `terrain.heightfield.perlin_fbm` are not command registrations and are
not counted.

## Naming contract

- Use `<domain>[.<feature-or-object>].<operation>`. A domain describes the
  capability being controlled; an argument identifies the particular instance.
- Use lowercase `snake_case` within a segment and dots between real scopes.
  Multiword operations such as `import_file` and `set_visibility` are valid;
  do not mechanically replace every underscore with a dot.
- Reserve bare root names for engine-wide operations. Current `help` and
  combined `stats` qualify. A future engine shutdown command should be
  `shutdown`; a future build/version query can be `version`. Neither is
  included as an implemented native command in this inventory.
- Keep straightforward domain actions short: `audio.play`, `window.resize`,
  `level.reload`. Add a scope when it distinguishes queue, dialog, job,
  settings, trigger, or diagnostic operations.
- Make property setters explicit (`audio.volume.set`), keep grouped setting
  edits as `configure`, and use `query`, `status`, `report` or `list`
  according to the existing result. Do not rename result schemas merely to
  make those words uniform.
- Names describe behavior rather than implementation technology:
  `window.screenshot`, not a command name exposing GLFW.
- A namespace may contain both an overall command and children:
  `stats`, `stats.cpu`, `stats.gpu`. This is deliberate.
- Preserve target/selection semantics. For example, `remove_selected`
  must not imply that an arbitrary track ID is accepted, and
  `actor.transform.set` still edits the root's local position/rotation.

## Registration ownership contract

The **domain owns the declaration, argument schema, native handler and provider
registration function**. Keep these together in the domain's source area and
owned target or focused adapter. The generated JSON shard follows that source
owner. A name prefix alone does not establish correct ownership.

`engine/runtime/command/` owns descriptors, name/schema validation,
authorization, registry lookup, dispatch, queues, completion and registration
tokens, plus registry introspection built-ins. It must not acquire Render,
Editor, Audio, Terrain or other feature handlers.

Application composition calls `RegisterRenderCommands(...)`,
`RegisterWindowCommands(...)` and other domain registration entry points,
supplies explicit services/resolvers, retains attachment tokens, and detaches
them before their dependencies disappear. It should not contain domain-specific
argument parsing, validation, command schemas or large handler lambdas.

A provider is a boundary adapter, not permission to invert dependencies. A
Render command adapter can consume neutral command/settings/capture contracts
and injected host services. Do not make Render depend on
`RuntimeGlobalContext`, `RuntimeScreenshotService`, concrete Editor UI or
MCP. Keep async completion, in-flight work and token teardown with their existing
owners. Underlying GPU resource ownership and safe readback retirement stay in
Graphics/RHI.

The existing Gameplay, Stats and Editor bridges already have meaningful domain
ownership. They need no cosmetic relocation into a folder matching every name
segment. Conversely, mixed Render/Level handlers in Runtime composition need a
real provider boundary, not just a new filename.

## Complete native migration map

The coverage column records the pre-migration baseline: “Catalog” was already
declared, and “Legacy” required conversion. All entries are now in the catalog.
“Keep” retains the first-column name. Otherwise the first column is the removed
name and the second column is the current canonical native interface.

### Registry built-ins — Command

`engine/runtime/command/`; keep the existing built-in declaration and registration owner.

| Previous command | Canonical name | Baseline metadata |
|---|---|---|
| `commands.list` | Keep | Catalog |
| `help` | Keep | Catalog |

### Engine measurements — Stats

`engine/runtime/stats/`; reuse the performance-stats provider. CPU, GPU and combined measurements are cross-system telemetry, so their registration stays with Stats.

| Previous command | Canonical name | Baseline metadata |
|---|---|---|
| `cpu-stats` | `stats.cpu` | Catalog |
| `gpu-stats` | `stats.gpu` | Catalog |
| `stats` | Keep | Catalog |

### Window

`engine/runtime/window/`; extend the existing Window command provider for full-window capture. Runtime Screenshot supplies export/completion services through an injected callback; Window owns the schema and registration.

| Previous command | Canonical name | Baseline metadata |
|---|---|---|
| `capture.glfw_window` | `window.screenshot` | Catalog |
| `window.resize` | Keep | Catalog |

### Rendering

Render owns these declarations, schemas and registration under `engine/runtime/render/command/` in `RuntimeRenderCommand`. Render resolves settings and capture views; a small adapter may depend on Runtime Command. Runtime injects settings submission, image export and host-target access without Render including Runtime global state or concrete Editor types.

| Previous command | Canonical name | Baseline metadata |
|---|---|---|
| `render.height_fog_settings` | `render.height_fog.configure` | Catalog |
| `render.path_trace_fail_next` | `render.path_tracing.debug.fail_next_dispatch` | Catalog |
| `render.path_trace_probe` | `render.path_tracing.probe` | Catalog |
| `render.path_trace_settings` | `render.path_tracing.configure` | Catalog |
| `render.screen_space_ao_settings` | `render.screen_space_ao.configure` | Catalog |
| `render.temporal_aa_settings` | `render.temporal_aa.configure` | Catalog |
| `capture.screenshot` | `render.screenshot` | Catalog |

### Level lifecycle

The `RuntimeLevelCommand` adapter under `engine/runtime/level/` receives the existing application reload operation. Runtime composition owns application teardown/recreation and supplies that operation; the provider does not take ownership of the whole Runtime context.

| Previous command | Canonical name | Baseline metadata |
|---|---|---|
| `level.reload` | Keep | Catalog |

### Gameplay Actors

Reuse `engine/runtime/gameplay_command/`, the existing focused Gameplay command bridge. Its name describes its domain; it is not the generic `engine/runtime/command/` module.

| Previous command | Canonical name | Baseline metadata |
|---|---|---|
| `actor.control` | `actor.transform.set` | Catalog |
| `actor.list` | Keep | Catalog |
| `actor.query` | Keep | Catalog |

### Editor UI sessions

Reuse `engine/editor/ui/editor_ui_session_commands.commands.h` and its Editor-owned provider. UI session metadata must not move into Runtime Command.

| Previous command | Canonical name | Baseline metadata |
|---|---|---|
| `ui.sessions` | `editor.ui.session.list` | Catalog |
| `ui.snapshot` | `editor.ui.session.snapshot` | Catalog |

### Editor panels

Reuse `engine/editor/ui/editor_panel_command_provider.cpp`; these operate on Editor tool panels, distinct from the feature module named Panel.

| Previous command | Canonical name | Baseline metadata |
|---|---|---|
| `editor.panel.list` | Keep | Legacy |
| `editor.panel.show` | Keep | Legacy |
| `editor.panel.focus` | Keep | Legacy |

### Editor workspace

Reuse `engine/editor/ui/editor_workspace_command_provider.cpp`, the current Editor-owned bridge to workspace operations. Keep model/layout state with Editor Workspace; a future file move must preserve the model target's dependency boundary.

| Previous command | Canonical name | Baseline metadata |
|---|---|---|
| `editor.workspace.query` | Keep | Legacy |
| `editor.workspace.open_settings` | `editor.workspace.settings.open` | Legacy |
| `editor.workspace.set_split` | `editor.workspace.split.set` | Legacy |
| `editor.workspace.set_panel` | `editor.workspace.panel.set_visibility` | Legacy |
| `editor.workspace.set_lock` | `editor.workspace.lock.set` | Legacy |
| `editor.workspace.move_panel` | `editor.workspace.panel.move` | Legacy |
| `editor.workspace.save` | Keep | Legacy |
| `editor.workspace.reset` | Keep | Legacy |

### Audio Player

`engine/module/audio/`; reuse the Audio Player declaration/provider and session controller. Queue import here is the player's session operation, rather than arbitrary loading added to Render or Command.

| Previous command | Canonical name | Baseline metadata |
|---|---|---|
| `audio.clear` | `audio.queue.clear` | Catalog |
| `audio.import_file` | `audio.queue.import_file` | Catalog |
| `audio.import_folder` | `audio.queue.import_folder` | Catalog |
| `audio.loop` | `audio.loop.set` | Catalog |
| `audio.mute` | `audio.mute.set` | Catalog |
| `audio.next` | Keep | Catalog |
| `audio.pause` | Keep | Catalog |
| `audio.play` | Keep | Catalog |
| `audio.previous` | Keep | Catalog |
| `audio.remove_selected` | `audio.queue.remove_selected` | Catalog |
| `audio.seek` | Keep | Catalog |
| `audio.select` | `audio.queue.select` | Catalog |
| `audio.shuffle` | `audio.queue.shuffle.set` | Catalog |
| `audio.speed` | `audio.speed.set` | Catalog |
| `audio.status` | Keep | Catalog |
| `audio.stop` | Keep | Catalog |
| `audio.toggle` | Keep | Catalog |
| `audio.volume` | `audio.volume.set` | Catalog |

### Live2D

`engine/module/live2d/`; reuse its existing declaration and provider.

| Previous command | Canonical name | Baseline metadata |
|---|---|---|
| `live2d.model_report` | `live2d.model.report` | Catalog |

### Signal Lab

`engine/module/signal/tools/`; reuse the Signal Lab controller/provider. Source configuration, acquisition and trigger arming are distinct operations.

| Previous command | Canonical name | Baseline metadata |
|---|---|---|
| `signal.arm` | `signal.trigger.arm` | Catalog |
| `signal.configure` | `signal.source.configure` | Catalog |
| `signal.pause` | `signal.acquisition.pause` | Catalog |
| `signal.reset` | `signal.acquisition.reset` | Catalog |
| `signal.run` | `signal.acquisition.run` | Catalog |
| `signal.status` | Keep | Catalog |
| `signal.step` | `signal.acquisition.step` | Catalog |

### TTS

`engine/module/tts/editor/`; reuse its feature-owned controller and declarations. The present commands operate on the TTS editor's selected job/dialog, not a new universal Runtime TTS API.

| Previous command | Canonical name | Baseline metadata |
|---|---|---|
| `tts.cancel` | `tts.job.cancel` | Catalog |
| `tts.delete` | `tts.dialog.delete` | Catalog |
| `tts.duplicate` | `tts.dialog.duplicate` | Catalog |
| `tts.export` | `tts.dialog.export` | Catalog |
| `tts.generate` | Keep | Catalog |
| `tts.import` | `tts.dialog.import` | Catalog |
| `tts.settings` | `tts.settings.query` | Catalog |
| `tts.status` | Keep | Catalog |

### Panel feature

`engine/module/panel/panel_command_provider.cpp`; reuse its existing domain resolvers and registration lifetime.

| Previous command | Canonical name | Baseline metadata |
|---|---|---|
| `panel.report` | Keep | Legacy |
| `panel.set_text` | `panel.text.set` | Legacy |
| `panel.set_appearance` | `panel.appearance.configure` | Legacy |

### Terrain Viewer

`engine/module/terrain/tools/`; the current `TerrainViewerHost::RegisterHostCommands` owns six commands. A focused Terrain provider may be extracted within that module while the host retains attachment and registration tokens.

| Previous command | Canonical name | Baseline metadata |
|---|---|---|
| `terrain.regenerate` | `terrain.preview.regenerate` | Legacy |
| `terrain.cancel` | `terrain.generation.cancel` | Legacy |
| `terrain.execution_control` | `terrain.execution.control` | Legacy |
| `terrain.run_hydraulic_comparison` | `terrain.erosion.hydraulic.compare` | Legacy |
| `terrain.preview_status` | `terrain.preview.status` | Legacy |
| `terrain.bake` | Keep | Legacy |

## Cases that need a semantic migration

### Render and window screenshots

The current capture provider is already under
`engine/runtime/screenshot/`, not under generic Command. However,
`capture.screenshot` mixes render-target views and the presented application
window; `capture.glfw_window` provides the latter directly.

- `render.screenshot`: scene color, converted diagnostic targets and neutral
  host output targets. Render owns view semantics and capture scheduling.
  A standalone host supplies its output target through the existing neutral
  resolver; Render does not need to know Live2D implementation types.
- `window.screenshot`: full composited application client area, including UI.
  Window owns the command/provider contract and delegates the actual capture
  through existing capture/presentation services.
- Runtime Screenshot can retain path policy, PNG export, filesystem work and
  request completion. These concerns must not be duplicated in Render and
  Window or moved into Command core.

The removed capture.screenshot name is not an alias. MCP's existing
capture_screenshot(view="engine_window") option routes to window.screenshot;
other views route to render.screenshot. The live2d spelling remains a compatibility
view alias for host_output. Live2D attaches both providers with separate tokens.

### Render settings and level reload

Render declarations and domain handlers now live under render/command/;
the mixed Runtime-root declaration and height-fog provider files were removed.
The Level declaration and reload adapter live under level/. Runtime composition
supplies existing settings submission, render resolution and application reload
callbacks and retains the provider tokens. Render and Level remain separate
adapters with no feature dependency added to Command core.

### Terrain execution control

`terrain.execution.control` retains its current
`action = pause | step | resume` enum. Splitting it into three commands would
be an API/schema change beyond a naming-only migration.
`terrain.erosion.hydraulic.compare` retains the current operation on the
current preview; the name does not claim a general benchmark harness.
`terrain.preview.regenerate` retains the existing seeded 256x256 preview
behavior.

### Audio and TTS selection

Audio queue import remains a player-session operation. Clear still stops playback
and clears the queue; next/previous still select and play according to current
semantics. The short playback actions therefore remain valid.

TTS dialog import stores an owned WAV-backed saved dialog; duplicate/delete/export
operate on the selected saved dialog. Job cancellation operates on the selected
speech job. The new scopes expose these distinctions without inventing arguments
that the handlers do not accept.

## Applied migration contract

- All native metadata derives from the domain's macro header; generated native
  binders and MCP module shards share the semantic identity.
- Source paths establish module ownership. The offline generator rejects a
  feature namespace declared in another module, including Runtime-root filename
  workarounds. Gameplay's actor and Command's commands namespaces are explicit
  mappings. Native registration also enforces the lowercase grammar and root
  allowlist. These checks run once per generation/registration, not per frame.
- Runtime attaches domain providers, injects host operations and retains tokens.
  Runtime Screenshot adapts export requests/results and does not register native
  commands. Render and Window do not depend on Runtime global or concrete Editor.
- Repository consumers, active usage docs, MCP typed routing and generated
  artifacts use canonical names. Old names are deliberately absent, and this
  table records the breaking migration for external callers.
- Existing MCP sessions must reload the Python server to load changed tool
  routing; offline catalog content reloads by its existing identity mechanism.
- Heavy source validation is offline; no per-frame source scans, extra GPU waits,
  background validator or new shared mutable state was introduced.

## Validation and remaining scope

See the linked execution journal for actual builds, selected native/Python tests,
catalog audit/freshness and Debug Vulkan capture evidence. The original Level 0
inventory check is superseded by that implementation evidence. Dynamic plugin/Lua
registration and complete C++ reachability remain outside the source-shape audit;
this does not change the meaning of live availability or readiness.
