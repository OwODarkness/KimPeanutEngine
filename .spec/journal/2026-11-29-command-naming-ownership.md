# 2026-11-29 — Command naming and ownership

## Investigation and placement

Baseline HEAD: 61f2991. Pre-existing Command planning and MCP/startup changes
remain in the working tree; they must be preserved.

Operation: implement the [naming map](../../docs/command/.plan/C9-naming.md)
and [acceptance contract](../specs/command-naming-ownership.md).
Inspected Runtime global Render/Level handlers, root height-fog provider, existing
Screenshot/Window/Stats/Gameplay adapters, feature providers, metadata generator
and MCP callers. Reuse the existing providers/controllers and shared export
service; extract focused Render and Level adapters rather than a generic global
provider. Render/Window own capture command semantics; Runtime injects export
callbacks. Application composition retains settings/reload orchestration and
provider tokens. No new GPU ownership or background validation work is needed.

Compatibility decision: authorized direct canonical renames; update repository
consumers, retain the before/after Markdown map, and introduce no native aliases.
MCP's existing engine_window capture option explicitly selects window.screenshot.

## Implementation

Applied all 48 canonical renames and retained the other 26 names. All 74 native
definitions now use macro metadata in 15 owning headers and 13 generated module
shards. The generator reports `static-sites-accounted`, zero unresolved native
sites, and definition hash
`7b535fcd315b94a4fd6629031a70f8e28c6c115a03585b335041684b7dcc4a81`.
Runtime-root Render/Level metadata and the root height-fog adapter were removed;
the obsolete Runtime and Screenshot catalog shards were removed by generation.

- `RuntimeRenderCommand` under `render/command/` owns six settings/diagnostic
  handlers and rendered-capture registration. `RuntimeLevelCommand` under
  `level/` owns reload registration and translates an injected lifecycle result.
  Runtime composition now injects resolvers/settings/reload callbacks and retains
  registration tokens, instead of containing those schemas and handler bodies.
- Window owns full-window capture declaration/registration. Runtime Screenshot
  supplies export callbacks and result translation without registering commands.
  PNG/path policy and GPU readback ownership were reused. Live2D attaches both
  capture providers and releases both tokens before its services disappear.
- Editor Panel/Workspace, Panel and Terrain's 20 definitions were converted to
  macros in their existing domains. Existing Gameplay, Stats, Audio, Signal,
  TTS and Live2D owners/controllers were retained.
- Registration validates lowercase snake_case segments and the explicit global
  root allowlist. Generation also rejects domain/source-owner mismatches,
  including feature-named Runtime-root files. Explicit mappings retain the Actor
  Gameplay bridge and Command introspection names. These checks run during
  definition generation/registration, with no new per-frame checking or workers.
- Updated repository native/Lua/validation consumers and active usage documents.
  MCP typed stats use stats.cpu/stats.gpu/stats; screenshot routing separates
  rendered views from engine_window. A fresh MCP session exposed readiness
  treating a normal pending Game-lane stats request as failure; the bridge now
  polls that request within its existing readiness deadline, retaining fail-fast
  startup/protocol checks. Two regression tests cover pending completion and
  missing request IDs. Existing MCP/startup edits were preserved.

No feature dependency was added to Command core or Render core. Render's adapter
uses neutral contracts and injected callbacks; it does not include Runtime global
context, Screenshot service, Editor or MCP. The new command adapter targets have
no cycle. Native command names and old root registration-header APIs are breaking
changes; external callers must use the migration map. No aliases were introduced.

## Validation

Validation level: 3, because registration, async command completion, native target
composition and rendered/window captures cross Runtime/Render boundaries.

Commands and results:

```powershell
python -m unittest discover -s tools/command -p test_generate_catalog.py
.venv\Scripts\python.exe -m unittest discover -s mcp -p "test_*.py"
python tools/command/generate_catalog.py --generate --cpp-dir build/generated
python tools/command/generate_catalog.py --audit
python tools/command/generate_catalog.py --check
cmake --build build --config Debug --target KimPeanutEngine CommandRegistryTest ScreenshotCommandProviderTest WindowCommandProviderTest RenderCommandProviderTest PerformanceStatsCommandProviderTest GameplayCommandProviderTest -- /m:1
cmake --build build --config Debug --target KimPeanutEngine EditorPanelCommandProviderUnitTest EditorWorkspaceCommandProviderUnitTest PanelCommandProviderTest ScriptUnitTest -- /m:1
ctest --test-dir build -C Debug -N -R <affected-suite-pattern>
ctest --test-dir build -C Debug -R <affected-suite-pattern> --output-on-failure
ctest --test-dir build -C Debug -R '^(CommandLocalTransportTest|RenderCommandProviderTest)\.' --output-on-failure
ctest --test-dir build -C Debug -R '^CommandLocalTransportTest\.' --output-on-failure
git diff --check
```

The affected pattern is exactly the following 15 suites, each followed by a dot:
CommandConsoleModelTest, CommandExecutionContextTest, CommandLocalTransportTest,
CommandParserTest, CommandRegistryCompletionTest, CommandRegistryTest,
EditorPanelCommandProviderTest, EditorWorkspaceCommandProviderTest,
GameplayCommandProviderTest, LuaCommandBridgeTest, PanelCommandProviderTest,
PerformanceStatsCommandProviderTest, RenderCommandProviderTest,
ScreenshotCommandProviderTest and WindowCommandProviderTest. Preview selected
80 tests; all 80 distinct selected tests passed across the scoped run and the
necessary corrections/environment rerun. The full repository suite was not run.

Parser/generator: 9 tests passed. MCP: 13 tests passed. Native Debug targets and
the full engine linked successfully. The 54 baseline macro declarations retain
their flags, category, execution lane and argument schema, except the documented
removal of engine_window from rendered capture. A source comparison confirmed
the migration table equals all 74 generated canonical names, with no duplicate
targets. The only removed-name source references are explicit rejection tests.
Placement checks passed before and after edits. Final semantic review confirmed
domain-owned registration, injected service boundaries and unchanged GPU owners.

Corrections and environment distinctions:

- The first build named nonexistent Editor test targets without their Unit
  suffix, producing MSB1009 after the engine and preceding targets succeeded.
  The corrected target names above built successfully.
- The system Python lacks the configured MCP SDK and produced an import error;
  the repository `.venv` interpreter ran all 13 MCP tests successfully.
- Two new Render tests initially omitted Mutating capability and were correctly
  denied. Corrected test contexts passed all three Render provider tests.
- The transport test received an empty reply inside the sandbox; the exact
  scoped test passed outside the sandbox. No production transport behavior was
  changed. Its test assertion now includes the actual reply for diagnostics.
- The temporary fresh-session harness was corrected for the existing coverage
  status spelling and the installed SDK's snake_case result fields. Those were
  harness errors, not catalog or runtime failures.

### Runtime evidence

All engine launches used MCP outside the sandbox. Both matching GLFW30 windows
were verified visible on the Default desktop using their process IDs (Sponza
11524 and Audio Player 20416). Neither foreground focus nor performance acceptance
is claimed. Debug's normal Vulkan validation remained enabled; no backend or
validation configuration was changed.

Sponza: `launch_engine(mode="scene3d", build_configuration="Debug",
graphics_api="vulkan", startup_level="level/sponza.level",
extra_args=["--disable-path-tracing"])`. A fresh MCP stdio session attached to
the live engine and verified completed-frame readiness and matching catalog
identity. cpu_stats/gpu_stats/stats succeeded at frames 3226–3227. Runtime stats
confirmed hybrid_ray_query mode, path tracing inactive, ray-query shadows active,
viewport 1201x661 and camera approximately (10.80743, 1.59222, 0). Warm-up had
completed 120 frames; source texture bytes were 465409154 and resident texture
bytes 469882996. Startup asset operations reported no failures. These are Debug
correctness observations, not a performance sample or benchmark.

The Render-owned height-fog command completed through the safe-frame settings
route with fog disabled. The updated MCP capture tool produced and visually
verified:

- `save/screenshots/validation/command-naming-sponza-base_color-20261129.png`
- `save/screenshots/validation/command-naming-sponza-scene_color-20261129.png`
- `save/screenshots/validation/command-naming-sponza-engine_window-20261129.png`

The first two capture Render output at 1201x661; the third captures the entire
1920x1080 application client area including Editor UI. Textured Sponza geometry,
materials and lighting visually agree with the prior
`save/screenshots/validation/rg1-vulkan-raster-scene.png`, allowing for viewport
size differences. This was visual comparison, not a pixel-difference metric.

Standalone Audio Player: Debug Vulkan launch, empty queue, no playback/import.
A fresh MCP session verified audio.status, live help for audio.queue.import_file,
audio.volume.set and audio.queue.shuffle.set, then successfully executed
audio.queue.shuffle.set(enabled=false). Window capture produced and visually
verified `save/screenshots/validation/command-naming-audio-window-20261129.png`
at 1920x1080. The UI and provider commands functioned. Both validation processes
were stopped through the owning MCP server after captures.

## Limits and follow-up

- Existing MCP host sessions must restart their Python server to load changed
  typed routing/readiness code. A fresh stdio server was tested against both
  live modes; no raw JSON-lines IPC was used for engine validation.
- Audio Player's existing native startup phase remains instantiating_level even
  after UI frames and commands work. Standalone validation attached without the
  optional readiness wait; native startup-phase reporting is separate follow-up.
- Dynamic plugin/Lua registrations and general C++ reachability are outside the
  source-shape audit. Source metadata does not imply every provider is attached
  in one runtime mode.
- OpenGL runtime, Live2D/Terrain/Signal/TTS mode interactions and audio playback
  were not rerun. Their affected providers built; relevant native contracts and
  schemas were checked. No GPU scheduling, shader, render graph or resource
  lifetime algorithm was changed.
- No performance benchmark, full CTest, commit, generated binary or capture was
  added to Git. Pre-existing MCP/startup changes remain preserved.

## Changed areas and files

Commit boundary: native naming/ownership, generated artifacts and MCP canonical
routing are staged independently of the pre-existing startup-lifecycle work.
The pending-readiness correction and its two tests remain with those startup
changes. The naming commit retains HEAD's already asynchronous readiness path;
its staged MCP snapshot passed all 11 applicable MCP tests using the repository
interpreter (`python -m unittest discover -s build/naming-commit-snapshot/mcp
-p "test_*.py"`). Working-tree
validation above covers the combined state and is not evidence that unrelated
startup changes were included in the naming commit.

- Runtime composition: `engine/runtime/CMakeLists.txt`,
  `runtime_global_context.cpp` and `.h`; removed the mixed Runtime-root command
  declarations and root height-fog provider/declaration files.
- Command: `engine/runtime/command/command_name.h` and `command_registry.cpp`.
- Render: new `engine/runtime/render/command/CMakeLists.txt`,
  `render_command_provider.h`/`.cpp`, `render_screenshot_command_provider.cpp`
  and `render_commands.commands.h`; parent Render CMake attaches the adapter.
- Level: new `level_command_provider.h`/`.cpp` and `level_commands.commands.h`
  plus `engine/runtime/level/CMakeLists.txt`.
- Window/Screenshot: existing provider headers/sources and CMake links under
  `engine/runtime/window/` and `engine/runtime/screenshot/`; removed the old
  Screenshot-owned declaration header after splitting its entries.
- Existing domain metadata/providers: Gameplay and Stats; Editor UI sessions
  and the new Editor Panel/Workspace command headers; Audio, Live2D (including
  viewer bridge tokens), Panel (new declaration header), Signal, Terrain (new
  declaration header), and TTS. Panel viewer/provider usage strings were updated.
- Tests: affected Command, Editor Workspace, Gameplay, Stats, Panel, Screenshot
  and Lua command tests; new `runtime/render_command_provider_test.cpp` and its
  CMake target. Existing transport assertion now includes the reply diagnostic.
- Offline tooling: `tools/command/generate_catalog.py`, `test_generate_catalog.py`;
  canonical callers in `tools/compare_capture_regions.py`,
  `tools/validation/r6/runtime_replay.py`, and R7 fog/TAA validation scripts.
- MCP: `engine_bridge.py`, `server.py`, `test_engine_bridge.py`, `README.md`,
  `AGENTS.md`, `command_catalog.json` and regenerated `command/index.json`/module
  shards; added Level/Panel/Terrain shards and removed Runtime/Screenshot shards.
- Usage/design: repository `AGENTS.md`; Command architecture, API, built-in
  catalogue, transport, usage, module entry, C9 plan/map and roadmap;
  `docs/status.md`, Gameplay/Panel roadmap usage and Render usage references.
- Execution: this journal, `command-naming-ownership.md` spec and the superseding
  acceptance state in `command-static-catalog.md`. Temporary harnesses, build
  logs/evidence JSON and captures remain ignored workspace artifacts.
