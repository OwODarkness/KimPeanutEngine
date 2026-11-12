# ED6.3 Workspace completion

- Date: 2026-11-12
- Status: active
- Parent: [Editor roadmap](../../docs/editor/TODO.md#ed63--workspace-composition)

## Operation and acceptance

Persist and restore a versioned workspace layout (split ratios, panel visibility,
active tabs, placements, ordering, and floating geometry), recover floaters inside
the current viewport, and host a second real feature editor with `EditorWorkspace`.
The acceptance boundary is that model state is toolkit-neutral, persistence paths
belong to application composition, and feature panel content remains feature-owned.

## Existing candidates and placement

- `engine/editor/workspace/editor_workspace_model.*` owns split and panel state;
  extend it with a value-only layout snapshot because it already enforces region,
  split, active-tab, and placement invariants.
- `engine/editor/settings/editor_layout_settings.*` persists only SceneEditor's
  legacy splitter and tool-row format; reuse its atomic-write pattern, but keep its
  legacy schema adapter separate from the new per-workspace format.
- `engine/module/audio/editor/audio_player_editor.*` and
  `engine/module/terrain/editor/terrain_editor.*` own their workspace lifetime and
  can provide per-workspace paths below `save/workspaces/`.
- Audio and Terrain retain their own panel draw functions and business state; only
  their host composition and persisted workspace model move to `EditorWorkspace`.

## Consumers, lifetime, and validation

The layout value is captured/applied on the render thread with the workspace model.
Each feature editor owns its path and file-save lifecycle. Validation will compile
the workspace, Audio Player, and Terrain targets and run the placement evidence
command; visual window input and persistence across process restart still require
interactive acceptance.

## Progress and evidence

- Implemented the state snapshot and versioned atomic JSON store. Audio and Terrain
  pass separate paths below `save/workspaces/`; the workspace host owns viewport
  recovery and stable toolbar/tab/splitter drawing.
- Terrain's former fixed rectangles now use an explicit region/split preset and the same
  Workspace host as Audio. Its feature render callbacks stay in `TerrainEditor`.
- Workspace layout controls are grouped under the toolbar's `Settings` entry; the
  expanded panel remains anchored below the toolbar.
- The regular Engine still uses the legacy SceneEditor workspace, so it cannot display the
  shared Workspace toolbar. Added `Settings > Workspace Layout` to SceneEditor's main menu;
  it edits existing splitter and panel state through `UiContext` and uses the existing
  layout writer. `EditorUILib` and full RelWithDebInfo Engine builds passed, and the rebuilt
  GLFW30 window was verified on Default desktop in foreground. The menu interaction itself
  was not exercised.
- A visible Vulkan capture confirmed the toolbar placement and Canvas tab labels. During
  this check, a nested `WindowScope` startup failure was observed from the runtime log
  and fixed before the successful capture. The GLFW30 window was on the Default desktop;
  it was not the foreground process.
- `cmake --build build --config Debug --target EditorWorkspaceLib
  EditorWorkspaceSettingsLib AudioPlayerEditorUI TerrainEditor -- /m:1` passed.
  `cmake --build build --config Debug --target KimPeanutEngine -- /m:1` passed after the
  window-scope fix. `git diff --check` and `tools/agent/placement.ps1` passed.
- The toolbar Settings label change rebuilt all affected workspace, settings, Audio, and
  Terrain targets. The full app target then failed at link with LNK1168 because the output
  executable remained locked; the earlier validation process was already gone. The label
  has not been rechecked in a fresh window.
- The regular SceneEditor now exposes `Settings > Workspace Layout` and the Agent command
  surface `editor.workspace.query`, `editor.workspace.open_settings`, `editor.workspace.set_split`,
  `editor.workspace.set_panel`, `editor.workspace.move_panel`, `editor.workspace.save`, and
  `editor.workspace.reset`. The settings window displays `save/editor_layout.json`; placement
  records add an optional `open` value to the existing v3 JSON format so older layouts remain
  readable. Restore Defaults reapplies the captured startup layout and writes it immediately.
- The settings panel records hovered split children or the affected panel bounds. The toolbar
  component draws a 2 px amber border from the target dock/floating window's draw list, keeping
  it inside the target and below the later-submitted settings window. This preserves the
  general UI style while making the target region easy to find. Split/panel hover feedback
  has not been driven with pointer input yet.
- Follow-up correction: rectangle-intersection matching could highlight a neighboring dock
  when split and window bounds only partially aligned. Hover targets now use registered
  `EditorLayoutSlot` docks or stable floating-panel IDs. `EditorLayoutModel` derives the
  registered dock leaves beneath each splitter child; `EditorToolRowModel` confirms a dock
  has a panel registration. The view draws by exact dock/panel identity, and empty registered
  docks use the existing occlusion subtraction before drawing their outline. This reuses the
  layout tree and panel registry; it adds no shared UI dependency or new lifetime.
- `cmake --build build --config RelWithDebInfo --target EditorUILib -- /m:1` passed after the
  identity-target change. `git diff --check` and the placement evidence command passed. The
  ImGui balance script reports the existing conditional tab-strip `PushStyleColor` pattern;
  manual inspection confirms the pushes are counted and passed to `PopStyleColor`. No tests
  were run, and hover pointer input was not simulated.
- A fresh RelWithDebInfo build of `KimPeanutEngine` passed. A visible Vulkan `scene3d` app
  remained alive on the `Default` desktop and foreground. `commands.list`, `open_settings`,
  `query`, and full-window capture succeeded. The capture confirms the settings panel,
  persistence path, split controls, panel visibility, and save/reset buttons; it does not
  show an active hover outline. Capture: `save/screenshots/validation/workspace-settings-highlight.png`.
- No CTest or interaction automation was run. OpenGL, input-driven drag/split, workspace
  restart round trips, and SceneEditor's legacy-layout adapter remain acceptance work.

## 2026-11-12 verification follow-up

- Added focused workspace tests for duplicate panel registration rollback, absent optional
  regions, per-instance UI identity, repeated persistence writes/readback, and workspace
  command registration/deferred completion/queue rejection/argument validation.
- Added a headless ImGui occlusion test with two overlapping floating panels. It confirms
  their union blocks input to the workspace splitter and preserves its ratio.
- Windows workspace settings replacement now uses `MoveFileExW` with replace-existing and
  write-through semantics. The test writes the same layout twice, then reads and applies
  it. Its temporary file is under the build working directory rather than the AppContainer's
  redirected system temporary directory.
- Debug builds passed for `EditorUILib`, `AudioPlayerEditorUI`, `TerrainEditor`, both
  workspace test targets, and `KimPeanutEngine`. The focused CTest selection passed
  60/60, and `EditorUILifecycleTest.exe` passed 9/9.
- ED6.3 remains open. SceneEditor's legacy-layout adapter, direct exposed splitter and tab
  drag, post-fix hover-outline behavior, Audio/Terrain process-restart restoration, and
  OpenGL acceptance were not verified. A headless direct-splitter input attempt did not
  establish reliable activation and was not counted as passing. No commit was made.
