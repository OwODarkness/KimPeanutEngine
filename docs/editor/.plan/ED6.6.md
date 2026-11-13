# ED6.6 — Runtime and Presentation Boundary

- Parent: [ED6](ED6.md)
- Roadmap: [Editor TODO](../TODO.md#ed6--reusable-ui-and-editor-reconstruction)
- Execution spec: [Runtime presentation boundary](../../../.spec/specs/editor-ed6-6-runtime-boundary.md)

## Goal

Runtime coordinates application presentation at lifecycle boundaries without
knowing whether the implementation is SceneEditor, a feature tool, or another
presentation. The SceneEditor application composition supplies an adapter that
connects the concrete Editor to Runtime's existing neutral `IApplicationHost`
contract.

This stage does not make Runtime unaware of presentation or of every
editor-facing Runtime contract. It removes Runtime's knowledge of Editor's
concrete type, methods and UI details while preserving Runtime's ownership of
startup, thread, frame and shutdown order.

## Current coupling

`Engine` constructs and owns `editor::Editor`, includes `editor/editor.h`, and
calls its initialization, activation, workspace promotion, render, closing,
render-thread close, and clear methods. `RuntimeLib` consequently links
`EditorLib`, while `EditorLib` already links `RuntimeLib` for Engine and Runtime
services.

`IApplicationHost` already owns the application-facing presentation seams:
`InitializePresentation`, `RenderPresentation`, and `ShutdownRenderThread`.
Runtime host layout and factory selection live in Runtime; executable
composition lives in `engine/editor/main.cpp`.

## Ownership decision

Extend `IApplicationHost` with only the missing lifecycle events that are
already scheduled by `Engine`: initialize presentation services after Runtime
services exist, activate before startup commit, promote on the render thread
after commit, and begin closing before Runtime teardown progresses. Reuse its
existing render initialization, rendering, render-thread shutdown, and final
shutdown hooks.

The executable composition wraps the selected SceneEditor host in an
Editor-owned adapter. That adapter owns `Editor` and forwards all non-presentation
host behavior to the wrapped host. It calls the Editor lifecycle at the matching
hook. Audio, TTS, Signal Lab, Terrain, Live2D, and hosts without an Editor keep
their current host implementations and no-op lifecycle defaults.

`Engine` continues to own and drive one `IApplicationHost`. It does not own an
Editor pointer or include Editor headers. The Runtime target therefore depends
on the neutral host contract and not on `EditorLib`. This is a one-way static
target graph, not a claim that Runtime has no presentation responsibility.

## Lifecycle mapping

| Runtime point | Host hook | Thread | SceneEditor adapter action |
|---|---|---|---|
| After module setup and Runtime services are ready | `InitializePresentationServices` | Main/game | `Editor::Initialize` |
| RenderSystem/window are ready | `InitializePresentation` | Render | `Editor::InitEditorUI` |
| Scene startup is ready, before commit | `ActivatePresentation` | Main/game | `Editor::ActivateWorkspace` |
| Render thread observes startup commit | `PromotePresentation` | Render | `Editor::PromoteEditorWorkspace` |
| Loading, closing, and active presentation frames | `RenderPresentation` | Render | `Editor::TickPresentation` |
| Runtime teardown begins | `BeginPresentationClosing` | Render | `Editor::BeginClosing` |
| Immediately before RenderSystem releases presentation bridge | `ShutdownRenderThread` | Render | `Editor::CloseUI` |
| After render thread joins | `Shutdown` | Main | `Editor::Clear`, then wrapped host shutdown |

The existing startup promotion handshake remains in `Engine`; only its payload
changes from an Editor call to the generic host hook. Standalone owned-window
hosts remain on their existing render-thread path and are not wrapped. Shared
window feature hosts continue to use `InitializePresentation`,
`RenderPresentation`, and `ShutdownRenderThread` as before.

## Invariants

- Runtime owns frame scheduling and the game/render startup barriers.
- The application host and its presentation adapter outlive all callbacks.
- Editor ImGui state initializes, renders, closes, and releases its borrowed
  presentation bridge on the render thread.
- Editor receives Runtime services only after they are initialized and is
  cleared only after the render thread has joined.
- Closing presentation begins before Runtime services are torn down; the
  closing presentation may render until the renderer-release stage.
- Host callback failures preserve existing startup failure and rollback paths.
- Runtime, Render and Graphics gain no Editor headers or types.
- Standalone Audio, TTS, Signal Lab, Terrain, Live2D and Panel hosts retain
  their current window ownership and lifecycle behavior.

## Acceptance

- [x] `RuntimeLib` has no `EditorLib` link and no Editor include/type/call.
- [x] The SceneEditor executable supplies the optional Editor adapter.
- [x] Existing non-Editor host lifecycle paths and startup decisions are preserved.
- [x] SceneEditor load, activation, render promotion, loading/active/closing frames,
  and bridge-safe UI teardown keep their current order.
- [x] Focused Runtime host/startup tests, Editor lifecycle tests, and a full Engine
  link pass.
- [x] Optional-host builds link with and without SceneEditor presentation.
- [x] No visual or pointer interaction changes are introduced by this lifecycle
  ownership refactor; those remain separate acceptance work.

Validation evidence: [ED6.6 journal](../../.spec/journal/2026-11-13-editor-ed6-6-runtime-boundary.md).
