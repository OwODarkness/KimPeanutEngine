# Tool console, 2026-12-12

[Scope and invariants](../specs/editor-tool-console.md) · [Shortcuts](../../docs/command/usage.md)

## Implementation

The command model, workspace panel, Shader Lab queue and published render
graph already have owners. The console borrows their services through the
existing editor lifecycle. No new GPU objects, native windows, render passes
or process connections are required. The Render command provider identifies
the caller from its execution context. Shader Lab retains up to 16 immutable
run summaries with terminal JSON and reports submitted draw progress.
The editor decodes details only on a report change. Holding a graph pins a
single CPU observation. The Editor owns tool selection, pinning and CLI drafts.

The workspace handles both directions of dragging using the existing move
and float operations. Its saved layout supplies bounds when the window
reappears. New layouts register Console without a home region. Existing saved
placements remain valid. The backend reports title bar gestures and focused
shortcuts. It no longer treats ordinary edits as Enter submissions and
restores the text edit capacity after a callback replacement.

## Corrections and checks

MSVC failed internally when compiling two aggregate control initializers
inside table lambdas. Named descriptors compiled successfully. Tests caught
a lost keystroke following completion, a spurious submission from a second
panel, and a drop highlight taking focus before release. Explicit handling
of input capacity, declared submission actions and noninteractive preview
focus resolved these cases.

Debug CMake builds with `/m:1` succeeded for KimPeanutEngine, EditorUILifecycleTest,
EditorWorkspaceUnitTest, EditorWorkspaceCommandProviderUnitTest,
SceneEditorWorkspacePresetTest, UiRecordingContractTest, CommandRegistryTest
and RenderCommandProviderTest. Previewed the focused set with
`ctest --test-dir build -C Debug -N -R`, then ran it with
`--output-on-failure --timeout 20`. All 83 selected tests passed.
Input tests use the real inline ImGui backend and synthetic keyboard and
pointer events. They cover both drag directions, lock guards, close and
reopen, history, completion, focus, pinning and held observations.

Placement, whitespace checks and command catalog verification passed.
The ImGui scope checker passed on console tools, workspace and tests. The
backend checker counts both the exception and normal exits of the existing
CanvasInteractive method. The same two PopID warnings reproduce on
`df5cd930`. Manual review confirmed two pushes and two pops on each path.
No vendored code was changed.

## Live verification

Used the engine MCP launch, panel commands, lab operations, report polling,
window screenshots and stop on the Default desktop. Both Debug Vulkan
(validation module confirmed loaded) and Debug OpenGL ran the R7 raster
fixture with the raster pipeline. Lighting and GI analytic cases passed
on each API. A fresh SSAO selection was taken after layout changes, since an
earlier attempt correctly rejected an outdated selection. The A/A control
matched exactly. The radius-one candidate required quality review on both
APIs. Debug timings are diagnostic only. Released both fixtures and stopped
the validation sessions.

Inspected the floating agent run, history and completed Vulkan quality report,
the OpenGL progress view, and CLI and graph views. Local window captures
are under `save/screenshots/validation/tool-console-float-{vk,gl}-{live,lab}.png`.
The screenshots and test output are excluded from version control. The live
checks used panel commands. The inline backend harness supplied synthetic
keyboard and pointer events for the shortcut and drag checks.
