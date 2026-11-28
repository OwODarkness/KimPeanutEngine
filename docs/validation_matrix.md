# Validation Matrix

This document defines the minimum validation required for a change in KimPeanutEngine. It is the shared validation contract for developers, Codex, Claude Code, and CI.

## Principles

- Run the smallest validation that proves the changed behavior.
- Build and test affected targets rather than defaulting to a full build.
- Escalate when a public API, CMake wiring, or dependency boundary makes the impact uncertain.
- Distinguish an environment failure from a source-code failure.
- Runtime rendering changes require runtime evidence; successful compilation alone is insufficient.
- Rendering-feature validation must also launch the canonical textured Sponza
  level (`level/sponza.level`) and capture `base_color` and `scene_color` after
  texture residency settles. Compare against the prior working scene. A neutral
  material fixture such as `sponza_raster.level` is supplemental evidence only;
  missing archive products or failed material dependencies must be repaired and
  reported, never bypassed to claim the existing scene still works.

## Validation levels

For validation cost and scheduling, follow the
[optimistic/background policy](agent_implementation_workflow.md#validation-cost-and-optimistic-checking).
Reuse results for unchanged inputs; avoid redundant checks on the runtime fast
path or in the agent workflow. Heavy necessary checks may run in the background
on versioned immutable input while independent work continues. Collect required
results before acceptance, and do not run builds/tests during performance sampling.
This scheduling policy does not expand a focused check into full-repository CTest.

| Level | Purpose | Typical action |
|---|---|---|
| 0 | Documentation-only review | Inspect links, examples, and formatting; no C++ build |
| 1 | Compile affected target | `cmake --build build --config Debug --target <target>` |
| 2 | Unit or contract behavior | Run the affected CTest suite |
| 3 | Runtime smoke behavior | Run an executable such as `GraphicsSmoke` |
| 4 | Broad integration confidence | Full build plus regression tests for the affected dependency and consumer closure; full repository CTest is opt-in |

## Path-to-validation matrix

| Changed path or concern | Required minimum validation | Escalate to level 4 when |
|---|---|---|
| `docs/**`, `README*`, `AGENTS.md`, `.claude/**`, `.codex/**` | Level 0 | Documentation changes alter a command, build requirement, or public contract |
| `engine/runtime/core/**` | Level 1 for the affected target; Level 2 for an affected core consumer | A common public header or fundamental handle/type changes |
| `engine/runtime/asset/**` | Level 1 affected asset target; Level 2 asset tests or asset example | Asset identity, loader dispatch, ownership, or public API changes |
| `engine/runtime/audio/**` | Level 1 `AudioUnitTest`; Level 2 `AudioUnitTest` | Audio interfaces or shared runtime headers change |
| `engine/runtime/script/**` | Level 1 `ScriptUnitTest`; Level 2 `ScriptUnitTest` | Script/runtime integration or shared headers change |
| `engine/module/tts/**` | Level 1 `TTSExample` or the consuming target; inspect TTS module tests when added | Provider contract, Audio API, or module wiring changes |
| `engine/runtime/graphics/**` | Level 1 `GraphicsContractTest`; Level 2 `GraphicsContractTest` | Common RHI handles, pipeline descriptions, CMake sources, or public graphics headers change |
| `engine/runtime/graphics/backend/**` | Level 1 `GraphicsContractTest`; Level 3 `GraphicsSmoke` | Backend factory, common RHI contract, frame lifecycle, or cross-backend code changes |
| `engine/runtime/render/**` | Level 1 `RenderPassScheduleTest`; Level 2 `RenderPassScheduleTest`; Level 3 `GraphicsSmoke` | Render public API, renderer/RHI ownership, or a shared header changes |
| `engine/editor/**` | Level 1 editor target; Level 3 editor startup/render smoke when UI behavior changes | Editor/runtime or editor/graphics dependency wiring changes |
| shaders, materials, render targets, or presentation paths | Level 1 affected target; Level 2 relevant render tests; Level 3 runtime smoke or screenshot validation when available | Pipeline layout, shader interfaces, or backend-shared rendering contracts change |
| `CMakeLists.txt`, `cmake/**`, target dependencies, public headers | Reconfigure and build affected targets | The impact cannot be bounded to one module |

## Commands

The repository wrapper provides the standard entry point for agents and developers:

```powershell
.\tools\kp.ps1 validate
.\tools\kp.ps1 validate engine/runtime/render/render_scene.cpp
.\tools\kp.ps1 build RenderPassScheduleTest
.\tools\kp.ps1 test RenderPassScheduleTest
.\tools\kp.ps1 smoke
```

Use the wrapper for normal targeted validation. The raw CMake and CTest commands below remain useful for diagnosis and CI.

### Running one module's tests

Every test carries a label naming its module, taken from the directory under
`engine/test/unit`, so work in one subsystem does not pay for the rest:

```powershell
.\tools\kp.ps1 test -l render              # 145 tests, about 6 seconds
.\tools\kp.ps1 test -l "render|graphics"
ctest --test-dir build -C Debug -L asset   # the equivalent raw command
```

Before running a CTest selection, preview it and check that its count and names
match the changed behavior:

```powershell
ctest --test-dir build -C Debug -N -R "EditorUi|SettingsPropertyFields"
ctest --test-dir build -C Debug -R "EditorUi|SettingsPropertyFields" --output-on-failure
```

Test discovery can create many CTest entries from a single executable, so
inspect the preview rather than assuming a target name selects one test. Build
the affected targets first, then run tests for those targets, their changed
public contracts, and direct consumers whose behavior could regress. Do not
run unrelated module tests merely because they are present in the build tree.
The full suite remains required in CI; locally, run it only when the user or a
task contract asks for full CTest, or when a repository-wide change has no
defensible narrower test set. A full build and a complete test run are separate
choices.

Configure when no build tree exists or CMake wiring changed:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022"
```

Build an affected target:

```powershell
cmake --build build --config Debug --target GraphicsContractTest
cmake --build build --config Debug --target RenderPassScheduleTest
cmake --build build --config Debug --target GraphicsSmoke
```

Run a discovered CTest suite:

```powershell
ctest --test-dir build -C Debug -R GraphicsContractTest
ctest --test-dir build -C Debug -R RenderPassScheduleTest
ctest --test-dir build -C Debug -R AudioUnitTest
ctest --test-dir build -C Debug -R ScriptUnitTest
```

Run the complete suite only when the full-suite criteria above apply. Preview
the size before execution:

```powershell
cmake --build build --config Debug
ctest --test-dir build -C Debug -N
ctest --test-dir build -C Debug
```

`GraphicsSmoke` is an executable smoke test. Build it first, then run the produced executable from its CMake target output directory when runtime validation is required.

## Full-validation triggers

Use level 4 validation when any of the following applies. This means validating
the affected dependency and consumer closure; it does not automatically mean
running every unrelated repository test:

- A public header shared by multiple modules changes.
- A common RHI handle, `PipelineDesc`, command contract, or render-resource lifetime contract changes.
- CMake target dependencies or library boundaries change.
- A refactor changes Runtime, Render, Graphics, and Editor together.
- The changed-file mapping cannot establish a safe validation scope.
- The user explicitly requests full validation. Run the full suite only when
  they specify full CTest or the task contract requires it; otherwise validate
  the complete affected test set.

## Reporting

Every implementation report should identify:

1. Changed areas.
2. Validation level selected and the reason.
3. Commands run and their results.
4. Checks intentionally skipped.
5. Environment blockers or unverified runtime paths.

Example:

```text
Changed areas: render, graphics
Selected level: 3 — render recording reaches a backend execution path
Passed: RenderPassScheduleTest, GraphicsContractTest, GraphicsSmoke
Skipped: full build — no public API or CMake boundary changed
```
