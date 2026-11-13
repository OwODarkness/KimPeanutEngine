# ED6.6 Runtime presentation boundary

- Status: complete
- Owner: Editor / Runtime composition
- Parent TODO: [ED6.6](../../docs/editor/TODO.md#ed6--reusable-ui-and-editor-reconstruction)
- Stage design: [ED6.6](../../docs/editor/.plan/ED6.6.md)

## Objective

Keep Runtime responsible for application startup, frame scheduling, thread
affinity, and shutdown ordering while removing Runtime's knowledge of the
concrete Editor implementation. Runtime will drive presentation through its
existing `IApplicationHost` lifecycle; executable composition will connect the
SceneEditor host to Editor.

## Completed state

`Engine` owns and drives an `IApplicationHost`. Runtime still schedules
application presentation at its lifecycle barriers, but no longer includes,
owns, calls, or links the concrete Editor implementation. The SceneEditor
composition wraps the Runtime Scene3D host with `SceneEditorApplicationHost`,
which owns `Editor` and maps neutral hooks to its lifecycle. `EditorLib`
depends on `RuntimeLib`; `RuntimeLib` has no `EditorLib` target edge.

## Scope and non-goals

In scope:

- Extend `IApplicationHost` with the lifecycle transitions needed by the
  SceneEditor presentation.
- Add an Editor-owned host adapter that composes `Editor` with a wrapped host.
- Install the adapter in executable composition for `SceneEditor` hosts.
- Replace all concrete Editor calls and state in `Engine` with host lifecycle
  dispatch while preserving thread and startup barriers.
- Remove the `RuntimeLib -> EditorLib` target edge.
- Update ED6.6 stage documentation and record validation evidence.

Out of scope:

- Changing the Editor's UI, workspace, commands, layout, or input behavior.
- Reworking feature hosts that already implement their presentation lifecycle.
- Removing Runtime's application-presentation responsibilities.
- Removing the existing Render editor-composite pass contract.
- ED6.7 visual acceptance, interaction repair, or matched performance study.

## Operation placement

- Existing owner inspected: `runtime::IApplicationHost` already owns windowed
  application presentation setup, render, and render-thread teardown callbacks.
- Concrete operation: map Engine's service-ready, activation, promotion, closing,
  and final teardown barriers onto that host lifecycle.
- Chosen owner: `IApplicationHost` receives neutral lifecycle notifications;
  an Editor-owned adapter owns `Editor` and translates those notifications.
- Rejected placement: keeping `editor::Editor` in `Engine` preserves the target
  cycle and leaks UI policy into Runtime. A second standalone presentation
  interface duplicates the host lifecycle already used by feature applications.
- Lifetime: `Engine` owns the composed `IApplicationHost`; its adapter owns the
  wrapped Scene3D host and Editor until Runtime has joined the render thread.

## Invariants

- Runtime depends on the application host lifecycle, not on Editor internals.
- SceneEditor host initialization precedes Editor service initialization;
  Editor service initialization precedes render-thread UI setup.
- Activation occurs before startup commit. Workspace promotion completes on the
  render thread before the game thread reports startup ready.
- Presentation remains alive for loading and closing frames, then closes on the
  render thread before RenderSystem releases the borrowed bridge.
- Final Editor state clears only after the render thread joins.
- Shared-window and owned-window feature hosts keep their existing lifecycle.

## Stages

1. Add the missing neutral host lifecycle notifications and document their
   thread/ordering contract.
2. Implement an Editor-owned SceneEditor host adapter and compose it from the
   executable after resolving the host descriptor.
3. Replace Engine's concrete Editor state/calls with host lifecycle dispatch;
   remove the RuntimeLib-to-EditorLib CMake edge.
4. Validate host, startup, Editor lifecycle, full Engine link, and selected
   optional-host configurations; update the roadmap and journal.

## Acceptance criteria

- [x] `engine/runtime/engine.*` contains no Editor header, concrete type,
  lifecycle method, or ownership state.
- [x] `RuntimeLib` does not link `EditorLib`.
- [x] The SceneEditor executable composes the Editor adapter only for the
  SceneEditor host layout.
- [x] SceneEditor lifecycle call order and failure propagation are preserved.
- [x] Existing standalone host startup, render, and shutdown contracts pass.
- [x] Relevant Debug targets and focused tests pass; optional-off full Engine
  target links.
- [x] User visual interaction work remains untouched.

## Validation record

See [ED6.6 journal](../journal/2026-11-13-editor-ed6-6-runtime-boundary.md)
for focused CTest results, enabled-host Debug builds, the reduced optional-off
Engine link, dependency inspection, and skipped visual checks.

## Validation plan

Use the validation matrix's focused build/test level. Preview exact CTest
selection before running. Build Runtime, SceneEditor/Editor, host tests, and the
full Engine target in Debug with `/m:1`. Use a reduced Vulkan-only configuration
with optional Terrain, Live2D, and Signal disabled to verify the core SceneEditor
composition. Do not launch the visual Engine in this stage; lifecycle order is
covered by focused host tests and source/target checks.

## Risks and open questions

- Error rollback must not call render-thread-only Editor teardown from the main
  thread; the existing Engine thread join and host shutdown sequence remains the
  authority.
- A closing UI must continue rendering during Runtime's staged teardown, then
  close before RenderSystem releases the editor presentation bridge.
- Hosts without an optional presentation must preserve current no-op defaults.
