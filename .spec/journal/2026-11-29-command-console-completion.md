# Command console live trie completion — 2026-11-29

## Objective and ownership decision

User confirmed that suggestions fail to appear while typing. Acceptance: editing
a command prefix shows registered dotted names immediately; typing does not
replace input, Tab still fills a unique match, and clicking a suggestion preserves
the remaining input. Empty/unmatched prefixes clear stale suggestions. Input and
suggestions remain visible after commands produce output.

Inspected CommandRegistry::CompleteCommandNames and its lifetime-maintained Core
Trie, CommandConsoleModel::HandleInput/ReplaceCurrentToken, CommandParser::Complete,
EditorConsoleComponent and the private ImGui text-input/virtual-list backend.
The trie supports dotted names. Edited events currently clear candidates; only
Complete events query them. The output virtual list consumes the remaining panel
height before input/suggestions are rendered.

Extend CommandConsoleModel's existing completion branch for edits, preserving
registry ownership and querying only on input events. Command-name prefixes use
the trie; argument prefixes reuse the parser. Keep layout and a bounded visible
suggestion list local to EditorConsoleComponent; draw the input and suggestions
before scrolling output. No trie replacement, registry copy, new cache/thread or
Runtime-to-Editor dependency is needed. Placement checks passed before editing
(build/console-completion-placement-before.log).

Validation: focused model/registry/parser tests and real ImGui keyboard/click
interaction regression in the existing EditorUILifecycleTest target. Build the
affected tests/engine sequentially, preview the CTest set, then exercise the live
console through the native UI command/session interface. Reuse unchanged RG2
evidence and preserve unrelated pending MCP startup work.

## Implementation and focused checks

CommandConsoleModel now populates candidates for Edited as well as Complete
events, using the existing lifetime-maintained registry trie for command names,
including leading whitespace. Edited never replaces text and suppresses empty
prefix inventories. Existing schema argument completion and token replacement
remain unchanged. Empty/no-match edits clear stale results.

EditorConsoleComponent draws its input and suggestions before the remaining-height
output list, limits visible suggestions to eight with narrowing guidance, and
uses the command text for stable suggestion IDs. No per-frame registry scan or
new cache/dependency is introduced in production. The test target explicitly
links the existing neutral widgets/private ImGui backend for interaction coverage.

Commands executed:

```powershell
cmake --build build --config Debug --target CommandRegistryTest EditorUILifecycleTest KimPeanutEngine -- /m:1
ctest --test-dir build -C Debug -N -R '^(CommandConsoleModelTest|CommandRegistryCompletionTest|CommandParserTest|EditorConsoleInteractionTest)\.'
ctest --test-dir build -C Debug -R '^(CommandConsoleModelTest|CommandRegistryCompletionTest|CommandParserTest|EditorConsoleInteractionTest)\.' --output-on-failure
cmake --build build --config RelWithDebInfo --target KimPeanutEngine -- /m:1
```

The first build exposed the new test's missing neutral UI include dependency;
adding UIWidgets/UIBackendImGui to that test target fixed it. Debug engine/tests
and RelWithDebInfo engine built successfully. The previewed set contains 17
affected cases. All 15 command/model/parser cases and the typing/Tab ImGui case
passed initially; the click/output case needed one additional frame for ImGui's
deferred focus request in the test harness. After that fixture-only correction,
previewed/reran both interaction cases: 2/2 passed. The unchanged 15 command cases
were reused. No full suite or performance measurement was run.

The real ImGui tests exercise character events without Tab, prefix narrowing,
unique-match Tab insertion, mouse suggestion selection, Enter execution with 32
data rows, and a 280x220 console with further suggestions still on screen.
Model tests also cover whitespace/cursor token replacement with existing arguments,
empty/unmatched edits, provider unregistration and typed enum argument suggestions.
Logs: build/console-completion-{debug-build-final,interaction-build,ctest-preview,
ctest-results,interaction-preview,interaction-results,release-build}.log.

Final placement passed for the changed model, console and tests, with the same
CompleteCommandNames|ConsoleInputEvent::Edited|EditorConsoleComponent search.
Semantic review confirms reuse of Command-owned completion/token/history state
and Editor-local layout state; no registry, Core trie or toolkit boundary changed.

## Runtime evidence and limits

Validation level: Level 3 runtime UI checks plus focused Level 2 contracts. Both
Debug APIs launched through MCP outside the sandbox with canonical textured
Sponza and --disable-ray-tracing. Vulkan PID 25104/GLFW30 handle 4589334 and OpenGL
PID 35352/handle 5966064 were verified visible on the Default desktop; foreground
equality was true at those checks. Startup reached ready with zero failed assets.
editor.panel.show opened the console and window.screenshot exported the full UI:

- save/screenshots/validation/console-completion-vulkan.png
- save/screenshots/validation/console-completion-opengl.png

Inspected both captures: the prompt is visible at the top of the console panel,
the remaining UI and textured scene render normally. Native UI semantic output
also reports console.command and the updated typing/Tab/history hint. No VUID,
validation error/warning, GL_INVALID or GL_OUT_OF_MEMORY markers were found in
the two task logs (mcp-engine-20261129T045751.628369Z and
mcp-engine-20261129T045901.365419Z). These captures have empty console input; they
do not establish live-engine typing/click behavior. That behavior is covered by
the real ImGui input-event regression tests above.

Desktop computer-use initialization failed with missing kernel assets (Windows
error 3), as in the earlier RG2 task. The native UI session only exposes snapshot
queries, so it cannot replace keyboard injection. No custom input automation or
console scraping was used. Live-engine typed suggestion visuals remain an
environment-limited check, not claimed as passing evidence. Debug task engines
were stopped; the rebuilt RelWithDebInfo Vulkan engine was launched for the user.
No performance claim is made from these correctness runs.

## Changed files and final review

- engine/runtime/command/editor/command_console_model.cpp
- engine/editor/ui/component/editor_console_component.cpp
- engine/test/unit/command/command_console_model_test.cpp
- engine/test/unit/editor/editor_console_interaction_test.cpp
- engine/test/unit/editor/CMakeLists.txt
- docs/command/usage.md
- docs/command/TODO.md
- .spec/journal/2026-11-29-command-console-completion.md

Only the test target gains explicit UIWidgets/UIBackendImGui linkage. Production
dependencies, command registration ownership and trie/token lifetimes are
unchanged. Source diff/placement and whitespace review passed. Unrelated pending
MCP startup changes remain untouched; no commit was requested for this fix.
