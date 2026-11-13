# ED6.5 SceneEditor composition and remaining tool migration

- Status: active
- Owner: Codex
- Parent TODO: [ED6 roadmap](../../docs/editor/TODO.md#ed6--reusable-ui-and-editor-reconstruction)
- Review: [ED6.5 findings](../../docs/editor/.review/ED6.5.md)

## Objective

Complete ED6.5 by moving remaining Editor tools to domain/SceneEditor owners,
using the toolkit-neutral UI and workspace APIs, and keeping SceneEditor-specific
assembly out of reusable presentation targets.

## Current state

Audio and Terrain use `EditorWorkspaceLib`; feature-owned Log, Settings, TTS,
Signal Lab and Live2D views use neutral UI. GPU Profiler and Debug Viewer bodies
are in `RenderEditor`. SceneEditor now composes its preset through
`EditorWorkspaceLib`; domain views are registered as `EditorPanelContent`, and
the host owns dock/floating windows, focus and deferred close. The legacy scene
layout reader remains for compatibility. Startup Profiler draws through a
neutral UI window container. Main-menu rendering now uses neutral `UiContext`
menu scopes and roles. SceneEditor now owns the Debug Viewer and Performance
Profiler panel adapters: it injects frame/UI timings and opaque render-target
registration into RenderEditor views, and forwards effective panel visibility
to Debug Viewer demand updates. Visible interaction acceptance remains open.
The unused `EditorExtensionRegistry` has been removed: repository search found
no registration callers, and its factory exposed `IEditorImguiRenderer` while
returning a component without the identity needed for workspace adoption.
The worktree also contains uncommitted ED6.4 changes; preserve them and avoid
unrelated cleanup.

The viewport image, pointer picking and transform gizmo now use neutral Canvas,
opaque render-target registration and the fitted image rectangle. Canvas can
build per-frame primitives from the pointer result before drawing; ImGui and
Recording backends implement that contract, and the gizmo consumes it without
ImGui types. Camera Settings, Viewport input/picking and Transform Gizmo now
compile in `SceneEditorLib` and use neutral controls/Canvas. SceneEditor adopts
`EditorWorkspaceLib`; menu rendering now goes through `UiContext`, while visible
interaction acceptance remains incomplete.

The generic workspace now stores floating-panel locks and per-region dock locks,
exposes them in workspace snapshots, and persists them with the existing v1
layout state. Missing lock fields in older layouts default to unlocked. Model
placement operations enforce locks as well as the tab-drag path, so action
controls cannot bypass a locked dock. SceneEditor uses the shared workspace,
which applies those locks to its registered panel placement. Visible lock
interaction remains unverified.

The shared profile footer now draws through `UiContext` and the existing generic
Plot API; the Plot supports an axis-free mode for compact sparklines and reports
axis/grid visibility in chart observations. Metric sampling and history remain
owned by `editor/profile`; rendering no longer calls ImGui directly from the
footer implementation.

Startup Profiler formatting, sorting, snapshot display and peak-memory tracking
now live in `EditorStartupLib` and draw through `UiContext`. Its movable window
uses the neutral UI window container rather than `EditorWindowComponent`.
Loading presentation, its view model and icosahedron also live there and draw through
neutral Canvas, retaining the CPU logo pixels, animated geometry and bloom
emission primitives. Editor composition supplies one cached `StartupSnapshot`
per frame to both views. Visible startup sizing and bloom acceptance remain open.

## Ownership record

- Hidden-child lifecycle and viewport capture release stay with the Editor
  panel-content lifecycle and the viewport consumer; the workspace reports
  effective visibility. This closes a concrete stale capture path without
  adding visibility policy to Runtime.
- Console history, completion, command execution and result formatting belong
  with Runtime Command's `RuntimeCommandEditor` target. The Editor component is
  a thin neutral-UI view and translates `UiContext` text events into the
  Command-owned console model. Generic text editing behavior stays in Editor UI.
- Asset browser/reference projection models and toolkit-neutral views belong to
  `AssetEditor` under `runtime/asset/editor`; SceneEditor retains shared model
  instances and thin Editor components only host those views. Catalog capture
  and reference-index synchronization run during panel update, outside drawing.
- Outliner, Inspector view, reflection-property widget policy and Gameplay model
  belong with Runtime Gameplay's Editor target; viewport selection,
  transform/gizmo policy and shared model assembly stay in SceneEditor. Inspector
  values use neutral controls; the Editor host owns mouse capture and camera
  suppression while a numeric control is active.
- Render diagnostic view state remains in `RenderEditor`; SceneEditor supplies
  timing snapshots and registers opaque render-target images.
- Numeric bounds and step conversion from `ReflectionPropertyMetadata` are
  shared Reflection operations: Settings and Gameplay Editor both consume them.
  Actor/component-scoped UI control IDs remain in Gameplay Editor because their
  composition depends on `ActorHandle` and `ComponentInstanceId`.
- Scene viewport extent, camera capture and scene picking stay in the
  SceneEditor viewport view; Render owns the target and ray construction, while
  Editor owns opaque image registration and neutral Canvas input.
- Canvas input-dependent primitives remain a neutral UI operation: the backend
  reports the current Canvas input, the view builds bounded normalized geometry,
  and the backend draws it in the same clipped region. SceneEditor owns gizmo
  projection, hit testing, drag state and edit submission; ImGui owns only the
  conversion to native input and draw commands.
- Workspace presets, SceneEditor menu actions, startup assembly and viewport
  geometry remain application composition, not `UIWidgets` behavior.
- Workspace lock policy belongs to `EditorWorkspaceModel`: dock locks prevent
  placement changes for docked panels, floating locks prevent window movement
  and placement changes, and panel visibility remains independently controlled.
- Profile metric sampling/history belong to `editor/profile`; neutral row and
  sparkline drawing use `UiContext` and the shared Plot implementation.
- Startup snapshot access remains injected by Editor composition. The
  `EditorStartupLib` view owns its sorting and presentation state, reuses Runtime
  Platform's `MemoryStatsSampler`; Editor composition supplies its window
  container separately from the feature-owned view.

## Stages

1. [ ] Verify SceneEditor's adopted workspace host and close remaining
   lifecycle/reopen and workspace ownership gaps; preserve registered
   panel IDs, queued commands, persisted layouts, occlusion and deferred close.
   Generic workspace locks now persist and gate both drag and menu placement.
2. [x] Move Console command state and behavior to `runtime/command/editor`,
   define only the neutral text interaction required to preserve
   submit/completion/history/caret behavior, and remove direct ImGui/GLFW
   dependencies from its feature view. Command model moved; the view remains
   an Editor host adapter.
3. [x] Move Asset tools/model and Gameplay tools/model to their domain Editor
   targets; keep shared selection/revision rules with each domain and SceneEditor
   assembly free of ImGui widget implementation. Asset Browser/Reference and
   Gameplay Outliner/Inspector views now use neutral UI; the SceneEditor components
   are host adapters.
4. [x] Move SceneEditor diagnostic adapters behind SceneEditor composition and
   neutral UI/presentation APIs. SceneEditor injects timing and opaque image
   registration into RenderEditor and propagates Debug Viewer visibility.
   [ ] Complete visible validation of image, input, timing, bloom and loading
   lifecycle contracts.
5. [ ] Remove remaining retired compatibility wrappers and backend leaks only
   after all in-tree consumers are migrated; close every ED6.5 review finding
   and validate enabled and optional target combinations. The unused renderer-
   exposing extension registry has been retired after a repository-wide search
   found no in-tree registrations.

## Acceptance criteria

- [ ] SceneEditor owns its workspace preset and feature composition; the shared
  workspace and UI targets contain no SceneEditor IDs or service pointers.
- [ ] Adding/removing a feature changes application composition and that
  feature's target, not the generic UI or workspace source lists.
- [ ] Editor feature/workspace views do not include ImGui headers or use ImGui,
  GLFW widget/input constants, native texture IDs or font pointers.
- [ ] Viewport capture releases on invisibility, close, focus loss and teardown;
  picking, gizmo hit testing and rendered image share one fitted rectangle.
- [ ] Console and workspace commands preserve IDs, pending completion teardown,
  close/reopen and saved-layout compatibility.
- [ ] SceneEditor and standalone modes build, and relevant lifecycle/workspace
  tests pass. Visible Vulkan/OpenGL interaction checks are recorded separately.

## Validation plan

Follow the project matrix: run placement checks before/after owner moves, build
affected targets serially in Debug, preview exact CTest selection with
`ctest -N`, and run direct contract/consumer tests. Scan moved targets for
ImGui/GLFW/Editor aggregate dependencies. Use visible external-desktop Vulkan
and OpenGL captures for window, canvas, viewport, workspace and shutdown paths;
do not claim visual acceptance from build output.

## Risks

- Current dirty worktree includes substantial ED6.4 and Settings changes.
- SceneEditor still participates in the known RuntimeLib/EditorLib cycle;
  removing that edge is ED6.6, not a reason to add new runtime dependencies.
- The new text-input callback is intentionally specialized for Console's
  completion/history behavior. Keep it optional and add capabilities only when
  another current consumer needs them.
- Visual acceptance must use the approved external launch path; prior launch
  attempts had Runtime command endpoint startup issues.
