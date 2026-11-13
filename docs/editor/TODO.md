# Editor TODO

**Status: ED1–ED3 implemented; ED4 loading wireframe present; ED5 implementation in progress, acceptance open.** Architecture and stage designs are mapped in [PLANS.md](PLANS.md); landed editor design is in [editor_module.md](editor_module.md). Parent work remains in the root [status ledger](../status.md).

## ED — Editor shell and layout

- [x] **[ED1 — Tabbed Editor Tool Row](.plan/ED1.md).** → [journal](../../.spec/journal/2026-09-13-editor-tool-row.md)

  - [x] Add an ImGui-free `EditorToolRowModel` for tab order, active tab, visibility, and dock state.
  - [x] Add a shared `EditorWindowVisibility` so a tab close, a window close, and a View-menu checkmark are one state.
  - [x] Replace the never-read `MenuItem::selected` with a per-frame `is_selected` query.
  - [x] Fix the terminal-close latch in `EditorWindowComponent` so a closed panel can be reopened.
  - [x] Host the Log and Console panels as tabs in one bottom row.
  - [x] Refactor the Console to a window component whose body is embeddable, without losing its hidden-state command drain.
  - [x] Let a tab be isolated into a standalone window and re-docked from its context menu.
  - [x] Preview the two drop destinations while dragging a tab.
  - [x] Add the **View** menu.
  - [x] Cover the model with headless tests.

- [x] **[ED2 — Editor layout model](.plan/ED2.md).** → [journal](../../.spec/journal/2026-09-13-editor-layout.md)

  - [x] Introduce explicit regions and a splitter tree so panel geometry stops being a hardcoded ratio in each component.
  - [x] Reflow siblings when one region is resized.
  - [x] Add a resizable splitter for the tool row.
  - [x] Persist layout state rather than relying on `imgui.ini` geometry alone.
  - [x] Keep every geometry decision in an ImGui-free model so tiling, reflow, and clamping are unit-tested.

- [x] **[ED3 — Magnetic placement](.plan/ED3.md).** → [journal](../../.spec/journal/2026-09-13-editor-magnetic-placement.md)

  - [x] Drag a tool-row panel across the workspace with a ghost preview of the target region.
  - [x] Snap on drop into the resolved region, leaving the strip.
  - [x] Host the GPU Profiler and Debug Viewer as tool-row panels, freeing their two regions.
  - [x] Persist placements, with version 1 layout files still readable.
  - [x] Cover region identity, placeability, and the whole drop rule with headless tests.

- [ ] **[ED4 — Loading Wireframe Icosahedron](.plan/ED4.md).**

  - [ ] Add a loading-safe 12-vertex, 20-face, 30-edge projected wireframe model.
  - [ ] Draw rear and front edge layers with ImGui in the unused left visual rail.
  - [ ] Suppress the visual responsively before it can overlap loading telemetry.
  - [ ] Preserve a presentation-local seam for a later bounded fault/glitch style.
  - [ ] Validate active-loading, narrow-window, and failure states on Vulkan and OpenGL.

## ED5 — Selective editor UI bloom

Canonical design: [ED5](.plan/ED5.md); active execution contract:
[spec](../../.spec/specs/editor-selective-ui-bloom.md). ImGui core and vendored backend sources
remain untouched. Editor owns effect policy and UI presentation; Render owns
the frame schedule, and Graphics owns physical GPU objects and synchronization.
Progress journal: [2026-10-02](../../.spec/journal/2026-10-02-editor-selective-ui-bloom.md).

- [ ] **ED5.1 — Contracts and baseline:** freeze color/callback/texture rules,
  loading-safe frame access, copied markers, and Vulkan/OpenGL baseline captures.
- [ ] **ED5.2 — RHI UI adapter:** establish zero-emission UI/image/input parity,
  correct linear presentation, uploads/offsets, and safe resize/teardown.
- [ ] **ED5.3 — Small bloom slice:** one bounded emission region, half-resolution
  filtering, ordered halo composition, global disable, and both-API captures.
- [ ] **ED5.4 — Integration and acceptance:** theme presets, Log text, loading
  wire and selected label, budget/failure behavior, retirement stress, and
  matched RelWithDebInfo performance evidence.

The common Editor adapter now copies ImGui geometry and marker payloads, uploads
the font, presents a linear color canvas through Graphics, and records bounded
emission, half-resolution Gaussian filtering, and ordered halo composition.
Loading wire/status, the selected World Outliner row, and visible Log text
provide explicit source regions; the Tool menu's **UI Glow** switch disables
them. Log rows keep their configured colors and selection backgrounds stay
crisp. Runtime captures show the Log text bloom on Vulkan and OpenGL. OpenGL
currently differs in UI color and needs correction before cross-backend
acceptance. Retirement stress, selected-row visual verification, and
RelWithDebInfo measurements remain open.

Acceptance requires readable base UI, explicit emission only, clipped sources,
later-window occlusion, no accidental scene-image bloom, and loading presentation
independent of scene readiness. No implementation/runtime result is claimed.

## ED6 — Reusable UI and Editor reconstruction

**ED6.0 baseline frozen; ED6.1 accepted.** Canonical
[design](.plan/ED6.md),
[baseline review](.review/ED6.md),
[scope](../../.spec/specs/editor-ui-reconstruction.md), and
[planning evidence](../../.spec/journal/2026-11-10-editor-ui-reconstruction.md).
The intended boundary is stricter than the current implementation: all feature
and workspace views use Editor's general toolkit-neutral UI API; only the Editor
ImGui backend may include/call ImGui. ED6 separates that API/backend,
workspace hosting and SceneEditor composition. Preserve existing Settings work
and independent ED5/SET3 acceptance.

- [x] **ED6.0 — Baseline and ownership.** Froze the target/include and direct
  toolkit dependency graph, live component owners/lifetimes, extension callers,
  scene/standalone layout references, panel commands and saved formats, Debug
  correctness tests, and a RelWithDebInfo UI build/submit sample. →
  [ED6.0 baseline review](.review/ED6.0.md)
- [x] **ED6.1 — Content and hosting.** Shared content update/draw/close lifecycle,
  optional layout participation, and tab/floating host coverage are implemented.
  Hidden upkeep and deferred, cancelled, and accepted close paths are covered. →
  [implementation journal](../../.spec/journal/2026-11-10-editor-ui-reconstruction.md)
- [ ] **ED6.2 — UI targets.** Extract UIWidgets/UIPresentation; a minimal UI
  consumer links without RuntimeLib, EditorLib or concrete feature tools. Migrate
  existing standalone presentation callers without requiring scene services.
  Provide Editor's general typed UI API (Button, Checkbox, Selectable, Combo,
  numeric/text inputs), keep ImGui private to its backend, and prove feature
  views compile without ImGui headers/types; exercise a recording backend.
  [Detailed plan](.plan/ED6.2.md),
  [scope](../../.spec/specs/editor-ui-ed6-2.md),
  [design-risk review](.review/ED6.2.md). Ordered gates: contract freeze;
  neutral core/recording; private adapter; session lifecycle; production Settings
  fields pilot; five host delegation paths; final isolation/runtime/performance
  acceptance. Stable identity/semantic descriptors and optional bounded internal
  layout observations are required preparation; agent endpoints/JSON schema and
  another production GUI backend remain follow-up work. Current implementation
  has neutral core/recording targets, a private inline ImGui adapter, Settings
  fields pilot, and shared session/frame plumbing. Independent smoke, full v1
  capability/lifecycle coverage, five-host/backend matrix, and matched performance
  evidence remain open; this stage is not accepted.
- [ ] **ED6.3 — Workspace composition.** In progress: Audio now uses the
  independent `EditorWorkspaceLib` with Audio-supplied region/split IDs and a
  neutral `UiContext` host for dock tabs, floating panels, close/reopen actions
  and split-ratio controls. Audio no longer links `EditorUILib`. The ED6.3 fixes
  now queue panel transitions at frame end, add Canvas tab dragging and splitters,
  use effective subtree minimums, scope native window identities, and make SceneEditor
  splitter/dock hit tests respect floating and tool windows with cancel-safe pointer
  ownership. SceneEditor save failures keep a retryable dirty latch. Audio's Workspace
  utility window now stops being submitted when closed. Versioned workspace layout
  capture/restore now covers split ratios, panel order/visibility/placement, active tabs,
  and floating geometry; Audio and Terrain persist separate files below `save/workspaces/`.
  Audio and Terrain open workspace controls from the host toolbar's Settings entry. The
  regular Engine's legacy SceneEditor now exposes `Settings > Workspace Layout` through
  the same general UI controls and its existing layout persistence path.
  The regular Editor Workspace Settings window can also be opened and controlled by
  `editor.workspace.*` commands; it shows the persisted layout path and can save or
  restore defaults. Hovering a split or panel entry outlines the affected workspace
  registered dock in amber, drawn by dock/panel identity so adjacent geometry cannot match
  accidentally and the settings window stays above it.
  SceneEditor placement records now persist panel visibility alongside dock and lock state.
  Terrain now uses `EditorWorkspaceLib` as the second feature consumer. SceneEditor
  has since adopted it with its own preset and persisted workspace. Float bounds are
  clamped into the current viewport. Legacy scene layouts convert into the workspace;
  a visible Vulkan Terrain capture confirms toolbar placement and readable Canvas tabs.
  Debug builds passed for Editor, Audio, Terrain, workspace tests, and the full Engine;
  60 ED6.3 CTest cases and 9 editor lifecycle cases passed. Headless ImGui verifies
  splitter occlusion by two overlapping floaters, and the versioned codec restores state
  after repeated writes. ED6.3 remains open for
  live splitter/tab drag acceptance, hover-outline verification after identity matching,
  Audio/Terrain process-restart checks, and OpenGL host acceptance.
  See the [ED6.3 interaction review](.review/ED6.3.md).
- [x] **ED6.4 — Log and Settings.** Log and Settings panels are composed by
  Editor into the generic workspace; `EditorUILib` no longer owns concrete
  Log/Settings services or Settings lifecycle. Background and Log colors live
  in Runtime Settings `editor.appearance`, with a read-only legacy import path
  from `config/settings.json` and explicit save to the central User store.
  Focused ownership, provider, Settings, and workspace checks pass; visible UI
  acceptance remains part of the broader ED6 validation.
- [ ] **ED6.5 — Other features and SceneEditor.** Migrate Console, Asset,
  Gameplay, Audio and diagnostics by owner; SceneEditor composes its preset and
  viewport/selection tools. Feature addition/removal does not edit generic UI.
  Route all feature/workspace drawing through Editor's general UI API, including
  focused custom-canvas/image/input contracts; retire direct ImGui usage there.
  The production `EditorUiHostLib` now serves Audio, TTS, Signal Lab, Terrain,
  Live2D and the UI smoke. Audio and Terrain use `EditorWorkspaceLib`; SceneEditor
  use `EditorWorkspaceLib`, with SceneEditor supplying its own preset and
  workspace persistence. Canvas image submission no longer creates a second
  ImGui item. Visible Canvas
  input behavior remains open. Console now uses the neutral text-input contract
  for submit, completion and history; its hotkey is SceneEditor-owned. World
  Outliner uses neutral list and selection controls. `ActorEditorModel` and the Outliner view now live in the
  `GameplayEditor` target. Console history, completion, execution, result
  formatting and async completion draining now live in
  `RuntimeCommandEditor`; its Editor component only translates neutral text
  events and draws the view. `AssetBrowserModel`, `AssetReferenceViewModel` and
  both neutral `UiContext` views now compile in `runtime/asset/editor` as
  `AssetEditor`; Editor components are window-host adapters. Catalog capture
  and reference-index sync happen during panel update, outside draw frames.
  Recording-backend contracts cover both views. UTF-8 file
  and folder pickers now live in the toolkit-independent `EditorFileDialogs`
  platform target, used directly by Audio and TTS. Actor Inspector model,
  property policy and view now compile in `GameplayEditor`; its Editor window
  adapter only hosts the neutral view and preserves numeric drag mouse capture.
  SceneEditor now composes its preset through `EditorWorkspaceLib`; registered
  panel bodies implement `EditorPanelContent`, and the host owns dock/floating
  containers, focus, deferred close and effective visibility. Asset Reference
  Viewer is a floating-only registered panel, and legacy scene layouts convert
  into the workspace model. Camera Settings, Viewport picking/capture and
  Transform Gizmo policy live in `SceneEditorLib`; Viewport drawing/input uses
  neutral Canvas and the backend owns native input/drawing conversion. Startup
  Profiler is a neutral `EditorPanelContent` in its own movable UI window. The
  Main-menu drawing now uses neutral `UiContext` menu scopes, stable IDs,
  semantic menu roles and Recording Backend coverage. The unused legacy ImGui
  splitter renderer has been removed. SceneEditor now registers the
  RenderEditor Debug Viewer and Performance Profiler, injecting frame/UI timing
  and opaque image registration; Debug Viewer demand follows effective panel
  visibility. The unused extension registry that exposed the ImGui renderer
  has been removed after a repository-wide search found no registration callers.
  Visible menu/workspace interaction and startup acceptance remain open.
  Generic workspace panel/dock locks persist
  in the v1 workspace codec, appear in semantic snapshots, and gate drag and
  menu/API placement paths. The shared profile footer now uses neutral `UiContext`
  and generic Plot for axis-free metric sparklines; visible layout acceptance
  remains open. Startup Profiler formatting, sorting, and tables now live in a
  separate `EditorStartupLib` using neutral `UiContext`; Loading presentation,
  its model and icosahedron also moved there and draw through neutral Canvas.
  Editor composition shares one `StartupSnapshot` per frame across both views.
  Visual Startup Profiler layout/bloom and menu/workspace interaction acceptance
  remain open.
  [Execution spec](../../.spec/specs/editor-ed6-5-scene-composition.md) tracks
  the owner-based implementation batches. [Component migration review](.review/ED6.5.md)
  records live owners and acceptance gaps.
- [x] **ED6.6 — Runtime boundary.** Runtime keeps responsibility for lifecycle
  ordering but knows only the neutral `IApplicationHost` presentation contract.
  Application composition owns the optional SceneEditor adapter; remove
  Engine's concrete Editor ownership/include and the RuntimeLib-to-EditorLib
  edge. Preserve core Scene3D, CLI, loading/promotion/closing order and
  standalone modes. Runtime still schedules presentation through the neutral
  host contract; it has no knowledge of Editor implementation details. See
  [stage design](.plan/ED6.6.md) and [execution record](../../.spec/journal/2026-11-13-editor-ed6-6-runtime-boundary.md).
- [ ] **ED6.7 — Final acceptance.** Remove compatibility paths; verify acyclic
  targets, UI-only/runtime-only links, legacy layouts and commands, optional
  builds, all enabled hosts and visible Vulkan/OpenGL lifecycle. Record matched
  RelWithDebInfo evidence for any presentation overhead change.
  Enforce toolkit-free feature/workspace code and public UI interfaces; ImGui
  stays within explicit backend implementation/test and vendored-integration scope.

## Deferred follow-up

- **Agent-readable GUI snapshots.** The [session snapshot proposal](.plan/ui-session-snapshot.md)
  defines the generic read-only query and snapshot contract. `UiSession::Query()`
  returns a pinned immutable GUI Semantic Interface view for consistent tree,
  element and style queries. The ImGui backend now captures actual logical
  bounds, active clip intersections and visible state; Audio Player's full
  snapshot includes coordinate conversion and role-specific state definitions.
  Snapshot serialization and query commands live in `EditorUISessionLib`; the
  endpoint is not yet a generic application composition service. Higher-window
  occlusion and resolved backend styles remain unavailable. Generic command
  composition, headless/multiple-session behavior, paging, cancellation and
  failure-path acceptance remain open.
- **Agent interaction, UI authoring and a second GUI backend.** Design the
  interaction and authoring contracts separately. Evaluate a second production
  backend against the neutral Editor UI API after ED6.
- Tab reordering and tab-strip overflow scrolling (the hand-rolled strip has neither).
- Detached windows currently lose the base window chrome (lock toggle, focus accent).
- The **loading tree** still places itself with ratios: `EditorLoadingComponent` is a
  centred fixed-size card and `EditorStartupProfilerComponent` is the one unlocked window
  left. The two overlap today (the profiler covers part of the card). ED2 left them alone
  as out of scope; unifying them onto a layout instance is a later stage.
- The Live2D viewer host builds an `EditorLogComponent` outside `EditorUI`, so that panel
  keeps the ratio path. Nothing outside `engine/editor` was changed to accommodate ED2.
- Splitter handles sit on the seam with no gutter, so a click within ~3 px of a seam
  reaches the handle rather than the panel beneath it. Chosen over gutters, which would
  change every panel's rect.
- **A drop never displaces a panel**, so the only destinations are the regions with no
  permanent occupant — the two the Debug Viewer and Performance Profiler left in ED3. A drop
  onto an occupied region floats the panel instead. Displacing, or better *splitting*, an
  occupied region needs the layout tree to grow at runtime and regions to be identified
  dynamically; that is a later stage, and it is what would remove the need for free space.
- No layout editor UI beyond placement: the set of regions is still fixed by the table in
  `EditorLayoutModel`, and a region's placeability is declared there rather than derived.
