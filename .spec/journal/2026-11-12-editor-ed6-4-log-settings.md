# ED6.4 Log and Settings migration journal

## 2026-11-12 — Investigation and implementation start

- Confirmed a clean worktree at `3dea407` before edits.
- Found `LogEditor` already owns its neutral Log view and Signal Lab consumes it;
  `EditorUI` still builds its host wrapper and owns the Log service pointer.
- Found Settings model/view sources under `runtime/settings/editor`, but they are
  compiled into `EditorUILib`; the Settings window's deferred-close state and
  calls are also owned by `EditorUI`.
- Selected `EditorToolRowComponent::AddPanel` as the generic composition seam;
  feature panels will be constructed in Editor composition and transferred to
  the generic host before promotion.
- Added a toolkit-free Runtime Settings schema/provider for Editor background
  and five Log level colors. The provider publishes copied revisioned values.
- Editor imports legacy `config/settings.json` values into Session only when
  every `editor.appearance` property still resolves from compiled defaults;
  missing files are ignored and Project/User/Session overrides win. Settings'
  existing explicit Save persists accepted values to the central User store.
- Removed legacy palette reads from `EditorUI` and `EditorUiHost`. Editor passes
  initial background into the generic host and applies later background/Log
  palette revisions on the render thread.
- Added provider/schema coverage in `EditorPresentationSettingsTest`.
  Initial execution exposed that Settings property keys disallow dots; changed
  them to canonical underscore keys and reran the suite successfully.
- `EditorLib` and `SettingsUnitTest` build successfully. The first EditorUILib
  compile exposed that generic workspace code still needs `config/path.h` for
  layout persistence; restored that narrow dependency without restoring the
  legacy settings parser dependency.
- Focused CTest preview selected 43 Editor/Settings cases; all 43 passed.
- Full `cmake --build build --config Debug --target KimPeanutEngine -- /m:1`
  succeeded. No application window was launched; this change is configuration
  integration and was validated through compilation and headless tests.

## 2026-11-12 — Settings presentation correction and visual acceptance

- User clarified that Settings must be an independent floating window rather
  than a docked ToolRow panel, and that navigation items and their details must
  occupy separate left/right regions.
- Kept window ownership and placement in Editor composition. The Runtime
  Settings view remains the owner of settings navigation and metadata-driven
  detail rendering; it now composes the existing `UiContext::Table` with a
  selectable left section list and right detail form. No new generic UI layout
  primitive or ImGui dependency was added.
- Runtime command queries reported `settings` as `location=floating`; opening it
  returned `floating=true`. Captured the final visible Debug/Vulkan window at
  `save/screenshots/validation/ed6_4_settings_split_navigation_details.png`.
- `EditorUILib` and the full `KimPeanutEngine` Debug target both built. Visual
  inspection confirmed the left navigation/right details split and persistent
  action footer. No CTest was run for this presentation-only adjustment.
- Placement evidence for `engine/runtime/settings/editor` passed, and
  `git diff --check` passed. The Runtime command interface was used; `ui.snapshot`
  and computer-control tools were not used.
- Added a neutral `ColorPicker` role over `UiColor`; the ImGui adapter renders it
  as a clickable swatch with `ColorEdit4`, while semantic snapshots encode its
  RGBA value as a four-number array. Settings metadata marks the existing four
  scalar color channels with `ReflectionWidgetSemantic::Color`; the Settings
  view groups channels by category into one picker and applies edits back to the
  same scalar draft fields.
- The first visual pass exposed duplicate channel editors after the grouped
  swatch. Fixed the view to skip the remaining channels in a rendered color
  group. The final screenshot
  `save/screenshots/validation/ed6_4_settings_color_picker_final.png` shows one
  swatch per Background/Log color and no separate RGB/alpha numeric controls.
- `UIWidgets`, `EditorUISessionLib`, `EditorUILib`, and the full Debug
  `KimPeanutEngine` target built successfully. `editor.panel.show` reported
  `settings` as floating. The popup path is implemented through ImGui's color
  edit control; this command-only visual pass did not click the swatch to open
  the popup. No CTest was run.
- Follow-up presentation: removed value-source labels from the Settings detail
  rows. The property form now uses the existing neutral two-column table, with
  titles in the left column and editors in the right. Added optional
  `UiControlDescriptor::show_label` so semantic observations keep the field
  label while the visible title is rendered only once. The Debug UI targets and full Engine build passed. The Engine process exited
  before its Runtime command endpoint accepted the follow-up request, so visual
  confirmation remains unavailable; no `ui.snapshot` call was made.
