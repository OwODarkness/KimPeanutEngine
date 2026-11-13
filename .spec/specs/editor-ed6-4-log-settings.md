# ED6.4 — Log and Settings ownership

## Objective

Move Log and Runtime Settings editor construction and lifecycle out of `EditorUI`.
Generic Editor UI and workspace code should accept only generic workspace panel
contributions and must not hold Log or Runtime Settings feature types/services.

## Operation and acceptance

Operation: compose domain-owned Log and Settings editor panels into the existing
SceneEditor workspace while preserving their current runtime access, settings
draft/save behavior, workspace visibility, and Log viewer consumers.

Acceptance:

- `EditorUILib` has no direct `LogEditor` link, LogSystem init field, or Settings
  model/window/access field and contains no concrete Log/Runtime Settings editor
  type.
- `LogEditor` remains reusable by SceneEditor and Signal Lab; its Editor host
  adapter is composed by `Editor`.
- `SettingsEditor` is a separate editor-only target under Runtime Settings,
  independent of `RuntimeSettings` and UI initialization.
- Editor background and Log level colors are registered as the central
  `editor.appearance` section. Legacy `config/settings.json` values import only
  when no explicit values resolve, and Settings Save writes them to User scope.
- Settings draft, pending, explicit save, failure, and deferred close behavior
  remains in the feature editor lifecycle.
- The engine, editor lifecycle, Settings editor, and Log consumers compile;
  focused Settings and workspace lifecycle tests pass.

## Placement record

Operation and acceptance: as stated above.

Existing candidates inspected:

- `engine/runtime/core/log/editor/LogEditorView`: owns Log snapshot projection
  and UI drawing; existing consumer is Signal Lab and an Editor host adapter.
- `engine/editor/log/EditorLogComponent`: currently couples the Log view to the
  generic window host and is created directly by `EditorUI`.
- `engine/runtime/settings/editor/SettingsEditorModel` and
  `SettingsEditorView`: already contain Settings drafts, apply/save and view
  actions, but their sources are injected into `EditorUILib`.
- `engine/editor/settings/SettingsEditorWindow`: owns deferred close behavior and
  is currently allocated, pumped, and rendered by `EditorUI`.
- `EditorToolRowComponent::AddPanel`: existing generic workspace composition
  seam, including ID/title, visibility, and dock placement.

Placement and reason:

- Keep Log snapshot/view logic in `LogEditor`; move creation to the Editor
  composition layer and pass the resulting generic panel through the existing
  tool-row registration seam.
- Create a `SettingsEditor` target beside Runtime Settings for model, view, and
  close-request policy. Keep a thin generic Editor host adapter in Editor that
  translates `EditorPanelContent` lifecycle to the feature API.
- Add a value-oriented generic workspace panel registration API to `EditorUI`;
  the workspace owns registered panels after promotion. This reuses the existing
  host and avoids adding a feature registry/callback framework.

Consumers, ownership/lifetime, dependencies, and validation:

- `Editor` creates panels after Runtime publishes its services and before the
  render-thread workspace promotion; panel adapters borrow Runtime services.
- `EditorUI` owns generic panel registrations until promotion, then
  `EditorToolRowComponent` owns their components; teardown remains before Runtime
  service teardown.
- `SettingsEditor` depends on RuntimeSettings and neutral UI widgets. It must not
  depend on `EditorUILib`, ImGui, or Editor host types.
- Validation is limited to affected Editor/Engine targets, targeted Settings and
  Editor lifecycle tests, and structural searches of EditorUI/CMake links.

## Scope

In scope: domain target split, generic panel contribution seam, Editor-level
composition, lifecycle forwarding, central Editor appearance settings and legacy
palette import, ownership/CMake updates, and focused tests/docs.

Out of scope: RuntimeLib/EditorLib cycle retirement (ED6.6), generic plugin
registration, changing workspace persistence format, or redesigning Settings
semantics.

## Validation record

- `cmake --build build --config Debug --target EditorLib SettingsUnitTest -- /m:1`
  succeeded.
- `ctest --test-dir build -C Debug -N -R
  "SettingsUnitTest|EditorPresentationLifecycle|EditorWorkspaceContribution|SettingsEditorTest|SettingsEditorModelTest|SettingsPropertyFieldsTest|EditorToolRowModelTest|EditorLayoutModelTest|EditorPresentationSettings"`
  selected 43 focused tests; all 43 passed.
- `cmake --build build --config Debug --target KimPeanutEngine -- /m:1`
  succeeded.
- Placement structural checks and `git diff --check` passed. No GUI launch was
  performed; visible settings-panel acceptance remains a broader ED6 check.
