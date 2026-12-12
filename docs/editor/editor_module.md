# Editor Module

The [Editor README](../../engine/editor/README.md) defines the current agreed
responsibility contract. The dated implementation snapshot below describes
existing structure and historical assumptions; use the README and
[ED6](.plan/ED6.md) for reconstruction boundaries.

The architecture/design map is [PLANS.md](PLANS.md). ED5's copied ImGui markers,
common frame-scoped RHI adapter, bounded filter passes, and loading/selection
accent integration are implemented in the working tree. Cross-backend color,
selected-row visual, retirement, and performance acceptance remain open. See
[ED5](.plan/ED5.md) and the [execution spec](../../.spec/specs/editor-selective-ui-bloom.md).

**Snapshot: 2026-08-26.** The editor is the engine's *core center*: a thin application shell that hosts the runtime engine and owns the tool UI on top of it. Its job is not to render or simulate — those belong to the runtime — but to be the hub that wires the runtime systems to the tooling UI, and to build/draw that UI.

The proposed startup loading presentation is designed in
[Asset LO3](../asset/.plan/LO3.md) and coordinated by the
[Asset Loading Progress spec](../../.spec/specs/asset-loading-progress.md).
Those documents do not describe landed Editor behavior yet.

The planned lifecycle keeps one `Editor` and one ImGui presentation stack, but
splits capabilities explicitly: loading-safe attachment on the game thread,
presentation initialization/ticking on the render thread, then workspace
activation and domain ticking on the game thread after scene commit. This is
important as the Editor grows beyond UI: viewport editing, selection, gizmos,
and play/edit behavior must not become render-thread Gameplay mutation merely
because their controls are drawn with ImGui. The concrete contract is owned by
[LO2](../asset/.plan/LO2.md#thread-and-tick-contract); current code still has
the coarser `Initialize` / `InitEditorUI` / render-thread `Tick` lifecycle.

## Core principles

1. **The editor is the core center.** One `Editor` object owns the whole tool surface, reaches every runtime system through a single hub (`EditorContext`), and is driven by the engine's boot/loop/teardown.
2. **`EditorUI` is the UI manager.** `EditorUILib` owns the ImGui context, component tree, and platform backends; `EditorLib` only orchestrates tools. Components never talk to the window or GPU.
3. **WSI and render are wrapped behind interfaces** so the UI system never hardcodes GLFW or a graphics API. `IEditorImguiWSI` (window/event) and `IEditorImguiRenderer` (drawing) are chosen by the active API at startup; components see only ImGui.
4. **Component UI design.** The UI is a composable tree of `EditorUIComponent`s — windows, controls, and editor-specific panels are all components that render themselves into the current ImGui context.

## Directory layout

```
engine/editor/
  main.cpp                           application entry (owns nothing; boots the engine)
  CMakeLists.txt                     EditorLib + EditorUILib (STATIC); shared target wiring
  editor.h/.cpp                      Editor — the core center
  context/
    CMakeLists.txt                   explicit sources → EditorLib
    editor_context.h/.cpp            instance-owned borrowed Runtime services
  ui/
    CMakeLists.txt                   explicit sources → EditorUILib; add_subdirectory(component)
    editor_ui.h/.cpp                 EditorUI — the UI manager
    component/
      CMakeLists.txt                 the widget/panel .cpp files, explicit
      editor_ui_component.h          EditorUIComponent — the component base
      editor_window_component.*      window shell (also the panel base)
      editor_window_visibility.h    shared open/closed state (ImGui-free)
      editor_tool_row_component.*    the tabbed bottom tool band
      editor_tool_row_model.*        its ImGui-free tab/visibility/dock state
      editor_layout_rect.h          the one screen-space rectangle type (ImGui-free)
      editor_layout_model.*          regions, splitters, and reflow (ImGui-free)
      editor_splitter_handles.*      draggable seams, drawn on the foreground list
      editor_{container,text,button,listbox,plot,tooltip,menubar}_component.*
      editor_{slider,drag}_component.h   header-only templated controls
      editor_scene_component.h       scene viewport (declared; impl pending)
      editor_camera_component.h      camera panel (declared; impl pending)
  platform/
    CMakeLists.txt                   explicit sources → EditorUILib
    editor_imgui_wsi.h               IEditorImguiWSI       (platform seam)
    editor_imgui_glfw_wsi.*          EditorImguiGLFWWSI    (GLFW implementation)
    editor_imgui_renderer.h          IEditorImguiRenderer  (render seam)
    editor_imgui_opengl_renderer.*   EditorImguiOpenglRenderer
    editor_imgui_vulkan_renderer.*   EditorImguiVulkanRenderer
  log/
    CMakeLists.txt                   explicit sources → EditorUILib
    editor_log_component.*           the log panel (a window component fed by LogSystem;
                                     hosted as a tab by the tool row)
  settings/
    CMakeLists.txt                   explicit sources → EditorUILib
    editor_settings.*                legacy config/settings.json palette importer
    editor_layout_settings.*         save/editor_layout.json read/write (ImGui-free)
  profile/
    CMakeLists.txt                   explicit sources → EditorUILib
    editor_metric.*                  EditorMetric base + EditorFuncMetric (the metric seam)
    editor_builtin_metrics.*         FPS / frame-time / memory metrics (sampler-injected)
    editor_profile_bar.*             bottom status bar component
```

Headers sit beside their sources, and everything is included via the **engine root** (`"editor/..."` paths), matching how runtime code is included. Both editor targets expose `${CMAKE_SOURCE_DIR}/engine` only as their project include root; their native UI dependencies remain private.

**Build structure.** [engine/editor/CMakeLists.txt](../../engine/editor/CMakeLists.txt) defines two STATIC targets. `EditorLib` contains `Editor`, instance-owned `EditorContext`, the SceneEditor application-host adapter, and Log composition; it links `RuntimeLib` + `EditorUILib`, with no native graphics/UI dependency of its own. `EditorUILib` contains `ui/`, `platform/`, `log/`, `settings/`, and `profile/`; it privately links Runtime services, ImGui, glad, `VulkanSDK`, and nlohmann. Every subdirectory has its own small `CMakeLists.txt` that adds sources explicitly with `target_sources` — no `file(GLOB)`, so a stray `.cpp` cannot silently join the build. `main.cpp` is deliberately in neither library: the root [CMakeLists.txt](../../CMakeLists.txt) compiles it into `KimPeanutEngine` itself.

Render-owned editor views live in [engine/runtime/render/editor](../../engine/runtime/render/editor/) and compile into the independent `RenderEditor` target. It links Render, the general `UIWidgets` contract and JSON support; it has no ImGui dependency. SceneEditor hosts those views in the dock workspace and injects frame-loop/UI timings and render-target image registration. Render retains ownership of published performance metrics, diagnostic-view demand aggregation and GPU targets.

`RuntimeLib` owns `Engine` and depends on the neutral `IApplicationHost` lifecycle. It does not include or link the concrete `EditorLib` implementation. The executable composes the SceneEditor host with `SceneEditorApplicationHost`, which owns `Editor` and translates service initialization, activation, promotion, render, closing and teardown hooks. `EditorLib` depends on `RuntimeLib`; the resulting target graph is acyclic. Runtime still schedules application presentation at its startup and frame barriers, without knowing Editor internals. Focused Runtime-owned bridges and neutral lifecycle contracts remain valid integration points.

## Editor — the core center

`Editor` ([editor.h](../../engine/editor/editor.h), [editor.cpp](../../engine/editor/editor.cpp)) is a thin shell with four responsibilities, each on a specific thread:

| Method | Thread | What it does |
|---|---|---|
| `Initialize(engine)` | main | Stores the `runtime::Engine*` and fills this Editor instance's `EditorContext` from Runtime's global context. No GPU work. |
| `InitEditorUI()` | render | `editor_ui_->Initialize(EditorUIInitInfo{...})` — ImGui + backend init must run where the GL/Vulkan context lives; the init fields are filled from the instance-owned `EditorContext`. |
| `Tick()` | render | `BeginDraw()` → `Render()` → `EndDraw()` on `EditorUI`. |
| `CloseUI()` | render | Shuts ImGui down before window teardown. |
| `Clear()` | main | Resets editor state after the render thread has joined (ImGui was already torn down there). |

Runtime drives the presentation lifecycle through `IApplicationHost`; the
SceneEditor adapter maps those hooks to `Editor::Initialize` on the main thread,
`InitEditorUI` on the render thread, `ActivateWorkspace` before startup commit,
workspace promotion after commit, frame rendering after input polling,
`BeginClosing`, bridge-safe `CloseUI`, and final `Clear` after the render thread
joins. Runtime owns these ordering barriers but has no Editor pointer or
Editor-specific calls.

## EditorContext — the hub

`EditorContext` ([editor_context.h](../../engine/editor/context/editor_context.h)) is how one Editor instance reaches Runtime. It carries **non-owning** pointers to the systems the tooling needs and clears those borrowed pointers when the Editor shuts down:

- `window_system_`, `render_system_`, `log_system_`, `input_system_`, `runtime_engine_`, `graphics_api_type_` — copied from `EditorContextInitInfo`, which `Editor::Initialize` fills from `runtime::global_runtime_context`.
- `editor` — back-pointer to the `Editor` shell.

Editor composition passes the required borrowed services to the tools that use
them; no process-global EditorContext is shared between Editor instances.

## EditorUI — the UI manager

`EditorUI` ([editor_ui.h](../../engine/editor/ui/editor_ui.h), [editor_ui.cpp](../../engine/editor/ui/editor_ui.cpp)) owns three things:

- `wsi_` (`unique_ptr<IEditorImguiWSI>`)
- `renderer_` (`unique_ptr<IEditorImguiRenderer>`)
- `components_` (`vector<unique_ptr<EditorUIComponent>>`) — the tool UI tree

`Initialize(EditorUIInitInfo)` runs on the render thread: `ImGui::CreateContext` + `StyleColorsDark`, then `CreateImguiBackends` picks the concrete WSI and renderer by `init_info.backend_type`, and finally the tool tree is assembled by one private builder per panel — `BuildMenuBar`, `BuildPlaceholderWindow`, `BuildLogWindow` (reads `LogSystem` each frame), `BuildProfileBar` (reads `engine` FPS and the platform `memory_sampler` via injected metric samplers). The init fields are a defaulted bundle (`EditorUIInitInfo` in `editor_ui.h`), mirroring `EditorContextInitInfo`; the builders keep `Initialize` an orchestration list so adding a panel is one more builder call, not more inline code. `BeginDraw`/`EndDraw` bracket the frame (`renderer_->NewFrame()` → `wsi_->NewFrame()` → `ImGui::NewFrame()`; the end side is currently a no-op), and `Render` iterates the components, then calls `ImGui::Render()` + `renderer_->Render()`.

Component code touches **only ImGui** — it never sees `GLFWwindow*` or a `Vk*` handle. That is the payoff of the next two seams.

## WSI + renderer seams (no GLFW / graphics-API hardcoding)

Both seams live behind one virtual interface each and are selected once, by `GraphicsAPIType`, in `EditorUI::Initialize`. The generic plumbing types are `WindowHandle = void*` and `GraphicsContext { GraphicsAPIType type; void* native }` ([base/type.h](../../engine/runtime/core/base/type.h)).

### `IEditorImguiWSI` — window + events
`Initialize(WindowHandle, GraphicsAPIType)` / `Shutdown()` / `NewFrame()`. The only implementation today is `EditorImguiGLFWWSI` ([editor_imgui_glfw_wsi.cpp](../../engine/editor/platform/editor_imgui_glfw_wsi.cpp)), which wraps `imgui_impl_glfw` and delegates to `ImGui_ImplGlfw_InitForOpenGL` or `InitForVulkan` by API type. A future SDL/Win32 backend is a new subclass — `WindowAPIType` already enumerates them, and nothing in the editor would change.

The scene viewport uses a separate injected `WindowSystem` seam for mouse
capture. Right-clicking the scene image enters capture and hides the OS cursor;
right-clicking again exits capture. `SceneViewportView` in `SceneEditorLib` owns
this transient state and sends `ISceneCameraControlSink` notifications. The
adjacent `CameraSettingsView` edits free-camera move speed through the same
sink; neither view accesses the possessed camera or Gameplay objects. Runtime
applies capture and speed requests on the game thread before ticking the world.
`EditorViewportComponent` remains a legacy window host that delegates to the
SceneEditor view until workspace composition migrates.

`TransformGizmo` lives under `engine/editor/scene/` in the SceneEditor target:
it owns translate-mode visuals, hit testing, drag state, and value-only
reflection edits. It consumes immutable
`ActorEditorSnapshot` data and never stores a Gameplay component pointer. The
viewport asks Render only for `ProjectScenePoint()`, which returns NDC values
while keeping the active camera private to Render. This is intentionally an
editor overlay for the first translate slice; a later depth-aware GPU gizmo
pass can reuse the same value-only tool state without moving gizmo policy into
Runtime.

### `IEditorImguiRenderer` — drawing
`Initialize(GraphicsContext)` / `Shutdown()` / `NewFrame()` / `Render()`. Two implementations:

- **`EditorImguiOpenglRenderer`** ([.cpp](../../engine/editor/platform/editor_imgui_opengl_renderer.cpp)) — `imgui_impl_opengl3`, `#version 450`. Loads `glad` itself (the legacy GL backend that used to own the proc table isn't in the build) and owns the per-frame clear (`0.1` gray) as a stopgap until the reconstructed scene renderer returns. This is the working path today.
- **`EditorImguiVulkanRenderer`** ([.cpp](../../engine/editor/platform/editor_imgui_vulkan_renderer.cpp)) — `imgui_impl_vulkan`, initialized from `VulkanEditorBridgeInfo` and records draw data through the frame-scoped `graphics::VulkanEditorBridge`. It owns ImGui's descriptor pool, sampler, and viewport texture descriptor, but only borrows backend device/swapchain/frame resources. It cannot retrieve a general command buffer, queue, context, or manager from `VulkanBackend`.

The seam's value: swapping GL ↔ Vulkan, or GLFW ↔ SDL, is a one-line change in the factory. No component or `EditorLib` tool logic is affected. Vulkan headers and `Vk*` values remain private to `EditorUILib`'s Vulkan renderer implementation.

## Editor appearance settings

The Editor background and per-Log-level colors live in the central Settings
catalog as `editor.appearance` and persist through the User settings store.
Their schema and neutral provider snapshot are in
[`editor_presentation_settings.cpp`](../../engine/runtime/settings/editor_presentation_settings.cpp).
Editor composition applies the snapshot to the generic UI host and Log panel;
neither `EditorUI` nor `EditorUiHost` reads domain configuration. Existing
`config/settings.json` files are supported as a read-only migration source when
the central section has no explicit values. The imported Session values become
persistent only when the user explicitly saves them in Settings.

## Component UI design

### Base + composition
`EditorUIComponent` ([editor_ui_component.h](../../engine/editor/ui/component/editor_ui_component.h)) is a single virtual `Render()`. Components hold `shared_ptr<EditorUIComponent>` children (`AddComponent`), so the UI is a **tree** drawn depth-first each frame — the ImGui immediate-mode idiom. Windows and containers add children; leaves draw one widget.

### Reflection actor tools

The reflection actor tools live under `engine/editor/actor/` and are created
only when Runtime promotes the frozen reflection catalog and both RF3 bridge
interfaces. `ActorEditorModel` is owned by `EditorUI` and runs on the render
thread: it loads one immutable `GameplayEditorSnapshot` per frame, owns the
single generational `ActorHandle` selection, correlates bounded pending edit
requests, and retains only short-lived copied diagnostics. `EditorWorldOutlinerComponent`
and `EditorActorInspectorComponent` borrow that model, so a row click and the
Inspector resolve the same snapshot in the same frame.

The Inspector's widget policy is pure Editor code. It maps RF2 scalar value
types, flags, enum metadata, ranges, and read failures to checkbox, enum,
integer, floating-point, string, or disabled presentation. Writable controls
submit `PropertyEditCommand` values through RF3; they never hold a Gameplay
pointer, `ReflectionObjectRef`, `IReflectionAccess`, or EnTT type and never
optimistically modify snapshot values. The default layout reserves a left
Outliner/Inspector column, a central viewport, the existing Debug Viewer, and
the bottom output log without overlap.

### Windows and containers
- **`EditorWindowComponent`** — the top-level shell: an ImGui window (`Begin(title_)` → `RenderContent()` → `End()`). It has **two geometry paths**. A window with a layout **slot** gets its rectangle pushed by `EditorUI` every frame and ignores `EditorWindowConfig` entirely; it is always pinned (`ImGuiCond_Always` + `NoMove`/`NoResize`/`NoCollapse`/`NoSavedSettings`) and has no padlock, because "unlock to move freely" is meaningless when the layout owns the rect. A window with **no slot** places itself from `EditorWindowConfig`'s viewport fractions and `locked`, applying them once (`ImGuiCond_FirstUseEver`) when unlocked so it moves and resizes freely, or every frame when locked; that path keeps the title-bar padlock and is what the Live2D viewer's log panel and the loading-tree Startup Profiler use. Subclasses override `RenderContent()` to draw panel-specific content and children; `SlotConfig(slot)` builds a slotted config carrying no ratio. `HasCloseButton()` defaults to **false** — a close button is a promise the window comes back, so it is only overridden where something can restore the window, and today nothing does: a region is permanent and the two self-placing windows have no owner that could reopen them. Tool-row tabs are the closable surface. Most editor panels are this subclass.

  The title-bar close is written to a **local** flag and routed out, never into a latch: closing a window is therefore reversible. `SetVisibility(EditorWindowVisibility*)` optionally binds a window to externally owned open state, so a host can own visibility and a View-menu item can restore a closed panel. `HasCloseButton()` returning false suppresses the close button and chrome, so a container host cannot be closed by its own title bar. Windows without a bound visibility keep the standalone `is_open_` behavior.
- **`EditorWindowVisibility`** — the shared, ImGui-free open/closed value type. A tab close, a floating window's X, a View-menu checkmark, and the console's `~` key all read and write one instance, so they cannot disagree.
- **`EditorToolRowComponent`** — the tabbed bottom band (`ED1`). It is a window component that **owns** its panels, which is what makes their `RenderContent()` reachable and keeps them out of the top-level component vector, so nothing renders them twice. It draws a hand-rolled tab strip, hosts the active panel's body, opens one standalone window per detached panel — pinned into its region's rectangle, or cascading when floating — and overrides `Render()` because a detached window's `Begin` must not nest inside the row's. It borrows `EditorLayoutModel` for both those rectangles and the drop hit test. It also draws the dashed **drop targets** for the free regions, and its drag preview ghosts the region the drop would use. The strip is hand-rolled rather than `BeginTabBar` because a tab item owns its active index internally and offers no close button, context menu, or drag-out.
- **`EditorToolRowModel`** — the ImGui-free tab order, active tab, visibility, and dock state behind the row. Entries live in a `std::deque` because each panel borrows a pointer to its entry's visibility for its whole lifetime. `ResolveToolRowDrop` turns a drag-release rect and point into a drop target, and `GetStripIndices` decides what the strip draws — both pure, so the rules that used to hide in the ImGui component are testable. `ShowInRowById` docks as well as opens, which is what makes "show this panel" bring an isolated **or pinned** one back. It must never include `editor_window_component.h`.
- **Placement (`ED3`)** — an entry that is not docked is either floating (`region` unset) or **pinned** into a free region (`region` set), in which case the row draws it at that region's rectangle instead of letting ImGui place it. `ResolvePlacementDrop` is the single rule behind the whole gesture: a free and empty region wins, an occupied or permanently occupied one falls through to the row-or-float answer. `PlaceInRegion` **refuses** an occupied region rather than displacing it, which is what keeps the panel owned by the row and no `unique_ptr` moving between the row and the component tree. `SetDocked(index, true)` clears the region, which is what makes the shipped "Dock to tool row" menus the return path. `GetPlacementRevision` lets `EditorUI` persist on change without holding a component pointer that three teardown paths would have to clear.
- **`EditorLayoutModel`** — the panel layout, in `ui/component/`. Named regions in a declarative splitter tree, resolved to `EditorRect`s once per frame. Fractions are parent-relative, which is what makes reflow automatic. ImGui-free and fully unit-tested: tiling, reflow, and splitter clamping are all pure. `RegionKey`/`RegionFromKey` are the stable keys a placement is stored under, `IsRegionPlaceable` says which regions no permanent panel owns, and `HitTestPlaceableRegion` is half-open on the far edges because regions tile — an inclusive test would give every shared seam to whichever sits earlier in the enum. See [ED2](.plan/ED2.md) and [ED3](.plan/ED3.md).
- **`EditorSplitterHandles`** — draws and drags the seams between regions. Not windows: strips of the foreground draw list plus a mouse test, run after every panel. A host window would have broken the mouse wheel for every panel and been covered by whichever panel was clicked last.
- **`EditorLayoutState` / `editor_layout_settings.*`** — the persisted split fractions **and placements**, stored in `save/editor_layout.json`. Tolerant on read: a missing, malformed, or unknown-version file yields defaults rather than stopping the editor, and the two halves are read independently so a bad split cannot cost the user a placement. Version 1 files are still read and simply carry no placements. `ApplyPlacementState` must run *after* the tool row has registered its panels, since a placement names a panel that has to exist.
- The legacy component wrappers and unused template headers were removed during ED6.5 cleanup; live controls use the neutral `UiContext` API, and dock/tab hosting uses the workspace host.

### Primitive controls
- Standard controls and plotted data now use Editor's neutral `UiContext` API; feature views own their styling and domain state.
- `EditorMenuBarComponent` / `EditorMainMenuBarComponent` — `Menu`/`MenuItem` (title, shortcut, enabled, selected, `on_click` command binding) model.

### Editor-specific panels
- **`EditorCameraControlComponent`** — camera config window (fov, move/rotate speed, near/far, reset) over a `RenderCamera*`.
- **`EditorLogComponent`** — the log window (`log/`). Created by Editor composition with Runtime's `LogSystem*` plus the `LogLevelColorTable` from `editor.appearance`, then transferred through the generic workspace contribution API. The panel filters by one log level or an ASCII case-insensitive substring across category, message, source path, and level. Drag across rows to select a range and press Ctrl+C to copy it, double-click a row to copy it immediately, or use `Copy filtered` to copy every matching row, including rows outside the visible scroll area.
- **RenderEditor diagnostics** (`engine/runtime/render/editor`) — `GpuProfilerView` consumes Render's published performance snapshot; SceneEditor supplies frame-loop plus UI build/submit timings. It presents per-pass CPU/GPU metrics and offers text/JSON snapshot copying. `DebugViewerView` preserves the per-panel-visible request/release behavior for diagnostic outputs and draws the borrowed Render target through the neutral canvas image contract. The Editor host registers the target image but owns neither the target nor demand aggregation.
- **`EditorStartupProfilerComponent`** — the loading-only AP1.0 profiler. It consumes copied Runtime startup snapshots and shows Asset phase costs, bytes, a completion-indexed operation ledger sortable by index/time/source/memory, type attribution, and sampled peak process memory without touching AssetManager state.
- **Loading wireframe (`ED4`, planned)** — [ED4](.plan/ED4.md) adds a loading-safe, CPU-projected wireframe icosahedron to the unused left visual rail. It submits only ImGui lines, remains owned by `EditorLoadingComponent`, and deliberately creates no Render/Graphics resource or scene-readiness dependency. Shader-driven full-image glitch processing is deferred until its ownership and early-startup availability justify a separate stage.
- **`EditorProfileBarComponent`** — the bottom status bar (`profile/`). Samples a list of injected `EditorMetric`s and draws them in one row, anchored to the bottom of the main viewport via public ImGui API only. It never sees the engine or Win32 — the metrics are the decoupling seam.

### Profile metrics (status bar)
- **`EditorMetric`** ([editor_metric.h](../../engine/editor/profile/editor_metric.h)) — the extension seam. `Name()` + `Sample()` (the latter returns the formatted string for the frame); the base owns an optional plot history (`history_capacity`, `0` opts out) that drives the sparkline. `EditorFuncMetric` wraps a value/plot sampler-lambda pair for ad-hoc readouts without a subclass.
- **Built-ins** ([editor_builtin_metrics.h](../../engine/editor/profile/editor_builtin_metrics.h)): `EditorFPSMetric` (engine FPS via an injected sampler), `EditorFrameTimeMetric` (ms, derived from the fps sampler by the caller — a self-measured clock would see the render loop's pacing sleep, not frame cost), `EditorMemoryMetric` (process + system free via an injected stats sampler). The render facade supplies API, render resolution, submitted G-buffer triangle count, and optional GPU utilization through `RenderSystemMetrics`; unavailable GPU telemetry is displayed as `N/A`.
- **Measurement lives in the platform layer, not the editor — and not the engine.** FPS is game-loop timing, so it stays in the engine (`Engine::GetFPS`). Memory is an OS query, so it lives behind a **platform seam**: `MemoryStatsSampler` (interface + `CreateMemoryStatsSampler(PlatformType)` factory, mirroring `WindowSystem`) with `WindowsMemoryStatsSampler` under `engine/runtime/platform/win/` (PSAPI/GlobalMemory, `psapi` linked into the `Platform` lib). `RuntimeContext` owns the instance; the editor reaches it through `EditorContext::memory_sampler_` and only consumes it through the injected sampler. The engine never touches the OS — it is platform-agnostic.

### Data binding style
Components hold **raw pointers** to engine data (`T*`, `const T*`, `RenderCamera*`, `LogSystem*`, `FrameBuffer`) and re-read them each frame; writes go straight back into the engine object. This is deliberate — it matches ImGui's immediate mode and keeps the editor dependency-light. The null guards on every bind are what keep an unset panel from crashing a frame.

## Threading

ImGui is not thread-safe and its backends require a live GL/Vulkan context, so **all ImGui work — context creation, WSI/renderer init, per-frame draw, teardown — runs on the render thread**. `Editor::Initialize`/`Clear` are the exceptions (main thread, no GPU). `Clear` must run *after* the render thread has joined because `CloseUI` already destroyed the ImGui state there; `Clear` only resets editor state. The render loop is: input poll → `editor_->Tick()` → swap.

## Current state

- **Minimal UI.** Today the tree is a **top menu bar** (`File`/`Edit`/`View`/`Tool`/`Help`), a **tabbed Tools row** in the bottom band hosting the log and other docked tools as switchable tabs (each closable, and either isolatable into its own floating window or **dragged into a free workspace region**, with the **View** menu sharing one state with the tab strip), a **`~` tool console** that floats by default and can dock as a tab, an **80%-wide left-and-centre column** holding the **Viewport**, a separate **20%-wide right column** holding Camera Settings above the **two free regions** the Debug Viewer and Performance Profiler left behind — drawn as dashed *drop a panel here* targets — and the **profile bar** (bottom status bar: FPS, frame ms, memory, graphics API, render resolution, GPU utilization when supplied by the backend, and submitted triangle count, with optional plots for frame time and memory). Both images preserve the render-target aspect ratio. Workspace panels are placed by [the layout model](.plan/ED2.md), so their rects come from the resolved regions and the seams between regions are draggable; they carry no padlock, because the layout owns their geometry. Only the windows that place themselves — the loading-tree Startup Profiler and the Live2D viewer's log panel — keep the title-bar lock control, where locked keeps their initial geometry and unlocked allows moving and resizing. `EditorViewportComponent` keeps the main Scene Color render target independent from the Debug Viewer. The Debug Viewer selects Scene Color, G-buffer, selection-mask, and shadow diagnostic outputs; selection is requested at the Render frame boundary, Render reuses its GPU conversion pass, and the editor borrows the resulting `RenderTargetView` without owning targets or registrations. A left click over the scene image selects an object unless it hits the editor-owned translate gizmo; the gizmo draws thick triangle-backed X/Y/Z handles plus a center pivot, updates the selected transform through the asynchronous editor bridge while dragging, and flushes the final axis value when the left button is released. A right click toggles mouse capture for camera traversal. The OpenGL renderer presents the color-texture token now; Vulkan presentation waits for its ImGui descriptor bridge. Log entry colors come from the central `editor.appearance` settings section; `config/settings.json` is only a legacy import source. The [tool console](../command/usage.md) keeps its active view and draft in the Editor. Its CLI uses Runtime's command model. Shader Lab and Render Graph read immutable experiment and graph observations from Render. A held observation retains CPU data only. The UI backend routes console shortcuts while its window has focus. Drag a floating title bar or a tab to an unlocked strip or an empty region to dock it. Dropping a tab on the body of an occupied region tears it off. Workspace placement is saved independently of the UI toolkit.
- **Deleted seeds (2026-08-13 restructure).** `EditorSceneManager`, `EditorActorControlPanel`, and the scene/camera component implementations were all-comment files and were **removed** during the directory restructure. They are the resurrection seeds for scene-picking + gizmos + the actor transform panel — recover them from git history, don't expect them in the tree.
- **Vulkan editor presentation** — `EditorImguiVulkanRenderer` records through `VulkanEditorBridge`, which brackets the swapchain UI pass and returns the image to present layout. The bridge is valid only during the active backend frame; Vulkan device/swapchain ownership and submit/present remain in graphics.
- **GL renderer owns the frame clear** — a stopgap until the render-module reconstruction restores the scene renderer.

## Follow-up seams

- **Rebuild the scene manager** — resurrect `EditorSceneManager`/`EditorActorControlPanel` against the reconstructed render module (scene viewport, click-to-pick, gizmos, actor transform panel).
- **Log window polish** — the `OutputLog` window is virtualized (`ImGuiListClipper` — only visible rows are laid out + formatted), reads a thread-safe snapshot (`LogSystem::GetLogSnapshot()` copies the buffer under the logger mutex), offers optional `Follow latest` plus a `Latest` jump button, filters by level and ASCII case-insensitive substring, and copies all filtered rows. Remaining: handling very long lines (they currently overflow horizontally, single-line).
- **Swap WSI abstraction** — SDL/Win32 `IEditorImguiWSI` implementations when the runtime supports those `WindowAPIType`s.
- **Runtime presentation boundary (ED6.6)** — complete. Runtime still schedules the neutral application-host presentation lifecycle, while the executable's SceneEditor adapter owns and calls the concrete Editor. `RuntimeLib` no longer includes or links `EditorLib`.
- **Simplify `EditorContext`** — the context is instance-owned and clears its borrowed service pointers at Editor teardown; replace remaining broad borrowed pointers only when their actual consumers can be narrowed.
