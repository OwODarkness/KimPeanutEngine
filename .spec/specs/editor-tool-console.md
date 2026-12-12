# Editor tool console

The existing grave-key console should let a developer move between command
entry, a Shader Lab experiment and inspection of the active graph with Tab.
The console starts as a floating window, keeping its workspace identity, saved
placement and command history. Drag the title bar to a tab strip to dock, or
drag a tab away from the strips to float it again.
Use Shift+Tab in reverse and Ctrl+Space or click for CLI completion. An edit
survives tool changes. Shortcuts must stay inside the focused console.

## Ownership

Reviewed EditorUI's hotkey and panel host, CommandConsoleModel, the toolkit
neutral UI API, the lab's queue and the graph observation publisher.
EditorConsoleComponent owns tool selection. The command model still owns
parsing, completion, submission and results. Render publishes immutable
experiment history and scalar progress, including the caller supplied by
the command provider. The Editor reads snapshots without issuing commands.
Graphics and scene scheduling have no new responsibilities.

The workspace host already resolves tab hits, occlusion, lock state and
deferred moves. Reuse its MoveToRegion and Float operations for both drag
directions. A title-bar move belongs to the UI backend. The workspace owns
target selection and saved bounds. Neither the console nor its tools should
implement a second window host or depend on a platform window.

## Acceptance

- Open and close with the existing key. Cycle in both directions, including
  with an active CLI input, and keep mouse selection available.
- Preserve history, autocomplete and draft text. Ignore unrelated focus.
- Test docking, tearing off and reopening with real ImGui pointer events.
- Identify the requester, active work, GPU wait, progress, results and errors
  without leaking GPU handles or changing an experiment.
- Keep graph inspection useful when timings are missing. Pinning an
  observation must not pause the scene.
- Exercise the inline UI, command and lab contracts and inspect visible
  Vulkan and OpenGL windows. Keep unrelated working changes intact.
