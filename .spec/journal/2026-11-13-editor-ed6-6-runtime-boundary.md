# ED6.6 Runtime and Editor boundary

Date: 2026-11-13
Status: complete

## Decision and placement

Runtime remains responsible for application startup, frame scheduling, thread
affinity and shutdown ordering. Its knowledge stops at the neutral
`IApplicationHost` presentation lifecycle; it does not know `editor::Editor`,
Editor UI/workspace APIs, or Editor lifecycle method names. The executable's
SceneEditor composition wraps the Runtime Scene3D host in
`SceneEditorApplicationHost`, which owns the concrete Editor and translates
the neutral lifecycle calls.

The existing `IApplicationHost` was inspected first because it already owned
presentation initialization, rendering and render-thread shutdown. Extending
that contract keeps Engine's orchestration and avoids a second lifecycle
framework. Runtime continues to depend on Runtime-owned contracts and systems;
the change removes the `RuntimeLib -> EditorLib` target edge and the Editor
implementation details from Engine.
The existing `GameplayEditorBridge` remains in Runtime: it owns immutable
gameplay snapshots and validated edit submission, with no Editor UI types. It
is a Runtime-side integration that should not be removed to claim total
Runtime/Editor independence.

## Changes

- Added neutral hooks for presentation service initialization, activation,
  promotion and closing to `IApplicationHost`.
- Added `SceneEditorApplicationHost` to own Editor and delegate all other host
  behavior to the wrapped Scene3D host.
- Composed the adapter in `engine/editor/main.cpp` only for the SceneEditor
  layout.
- Removed Editor ownership, headers, calls and the `EditorLib` link from
  Runtime Engine. Generalized the startup phase name while preserving the old
  enum spelling as an alias.
- Added host lifecycle contract and adapter tests. Added the Assimp runtime DLL
  copy required by the Scene3D host test's GoogleTest discovery process.

## Validation

- `cmake --build build --config Debug --target RuntimeLib -- /m:1` — passed.
- `cmake --build build --config Debug --target Scene3DHostTest SceneEditorApplicationHostTest -- /m:1` — passed.
- `ctest --test-dir build -C Debug -N -R "Scene3DHostTest|SceneEditorApplicationHost|RuntimeStartupTest|RuntimeLaunchOptionsTest"` — previewed 35 cases.
- `ctest --test-dir build -C Debug -R "Scene3DHostTest|SceneEditorApplicationHost|RuntimeStartupTest|RuntimeLaunchOptionsTest" --output-on-failure` — 35/35 passed.
- `cmake --build build --config Debug --target AudioPlayerMode TtsEditorMode SignalLabMode TerrainEditor Live2DModule PanelModule KimPeanutEngine -- /m:1` — passed; all listed feature hosts and the full enabled Engine linked.
- `cmake --build build/ed65-compat-minimal --config Debug --target KimPeanutEngine -- /m:1` — passed in the reduced Vulkan-only configuration with Terrain, Live2D, Signal and OpenGL disabled.
- Inspected `engine/runtime/RuntimeLib.vcxproj` and `engine/runtime/CMakeLists.txt`: RuntimeLib has no EditorLib project/link reference. `rg` found no Editor header, concrete type or call in `engine/runtime/engine.*`.
- `tools/agent/placement.ps1` on the changed lifecycle and composition sources — structural checks passed; semantic placement is recorded above.
- `git diff --check` — passed; Git reported only existing LF-to-CRLF working-copy notices.

## Limits

No GUI was launched and no visual or pointer interaction check was performed.
Those checks belong to ED6.5/ED6.7 and were explicitly left outside this
lifecycle boundary change. An initial attempt to use the Visual Studio
generator's `help` target failed because it has no `help.vcxproj`; the actual
named targets were enumerated from generated project files and built
successfully. One earlier GoogleTest discovery attempt lacked the Assimp DLL;
the test target now stages that DLL and the focused rerun passed. An earlier
attempt to build the CMake `Module` INTERFACE target failed because it has no
generated `Module.vcxproj`; its concrete enabled consumer targets were built
instead. The host test build emitted an `LNK4098` CRT conflict warning but
completed successfully; focused tests passed.
