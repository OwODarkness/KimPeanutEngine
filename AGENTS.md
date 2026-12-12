# KimPeanutEngine Agent Guide

This is the shared project contract for Codex, Claude Code, and other coding agents working in KimPeanutEngine. User instructions take precedence. Keep durable subsystem design in `docs/`, execution records in `.spec/`, and tool-specific behavior in native skill/config directories.

## Project map

KimPeanutEngine is a C++20 engine focused on rendering and infrastructure:

```text
Editor → Runtime → Asset / Resource → Render → Graphics RHI → OpenGL / Vulkan
```

- `engine/runtime/core` — common types, math, config, logging, async, and resources
- `engine/runtime/asset` — asset identity, loading, ownership, and dependencies
- `engine/runtime/graphics` — API-neutral graphics contracts and backends
- `engine/runtime/render` — render policy, materials, passes, frame data
- `engine/editor` — editor shell and ImGui tools
- `engine/test/unit` — GoogleTest unit and contract tests
- `docs/status.md` — current project state and milestone ledger
- `docs/dead_code.md` — intentionally inactive code; do not repair it as live code

## Start of task

For implementation work:

1. Inspect `git status --short`, `docs/status.md`, and the affected module docs.
2. Define the design boundary, concrete question, and acceptance criteria before non-trivial edits.
3. Read `README.md` when the subsystem or project convention is unfamiliar.
4. Follow [the validation matrix](docs/validation_matrix.md) and preserve unrelated user changes.
5. Review the final diff for accidental ownership, dependency, or API changes.

Do not start a broad refactor from a feature checklist alone. Diagnose first, then make the smallest coherent change.

## Ownership and reuse gate

Before non-trivial edits, follow [the implementation workflow](docs/agent_implementation_workflow.md).
Search existing operations and owners before choosing a destination file. Record
the operation, candidates inspected, chosen owner, and reason in the task's
existing spec or short progress note. Run `tools/agent/placement.ps1` with the
affected paths and a relevant search pattern before editing and during final
review. Its structural checks supplement the semantic review; passing them
does not establish correct placement.

Reuse or extend an existing domain owner first. Keep frame orchestration thin;
move cohesive algorithms and their state together. A local helper is valid when
its knowledge and lifetime are local. A new shared abstraction needs a current
consumer or a concrete ownership boundary, not hypothetical future reuse.
Completion evidence must state what was reused, what stayed local and why, and
any new dependency or lifetime impact. Do not add generic utility buckets or a
shared mutable state bag merely to reduce a file's size.

## Shared skills

Shared user-global skills use this portable layout:

- Canonical source: `%USERPROFILE%\.agents\skills\<name>\SKILL.md`
- Codex discovery root: `%USERPROFILE%\.codex\skills\<name>`
- Claude Code discovery root: `%USERPROFILE%\.claude\skills\<name>`

The native entries are Windows directory junctions to the canonical source. The global setup is machine-local and optional; if a shared skill is missing, continue with the project contract and report the limitation rather than blocking. Keep tool-specific skills in the corresponding native directory. Do not edit a shared skill through a junction path.

## Architecture boundaries

- Asset owns asset identity, loading, dependency tracking, and CPU-side asset lifetime. Render must not load arbitrary files.
- Resource processing converts CPU asset data into render-ready artifacts; it does not own GPU objects.
- Render owns scene policy, pass scheduling, materials, pipeline descriptions, and frame-local data.
- Graphics/RHI owns GPU resources, API execution, synchronization, and backend translation.
- Common render/RHI contracts must not expose Vulkan or OpenGL implementation types.
- Backend-specific code stays below the common graphics contract.
- Runtime may coordinate application presentation through neutral host contracts and use focused, explicitly owned Runtime-side bridges for editor-facing data. Runtime must not know concrete Editor implementation, UI, or workspace APIs. Keep the concrete `RuntimeLib` / `EditorLib` target graph acyclic; put cross-boundary lifecycle translation in application composition.
- Every GPU resource has one documented owner and is released only after submitted work is safe.
- Add abstractions only when a current data flow and consumer justify them.

## Design references

Use `docs/engine-reference/README.md` and the global `engine-reference` skill for cross-engine design questions. For complex architectural work, inspect a small amount of actual source from relevant reference repositories before finalizing the plan. Compare ownership, lifetime, data flow, synchronization, and performance assumptions; do not copy source. If repository access fails, record that limitation and use the local studies.

Relevant studies include Sakura (RHI/render graph), Piccolo (asset/resource layering), bgfx (cross-API contracts), and gkNextEngine (Vulkan-first submission and validation).

## Build and validation

Avoid redundant verification and validation that unnecessarily slows execution.
Prefer cheap **optimistic validation (乐观校验)** on the normal path, reusing
validated state until its revision changes. When expensive **full validation
(完整校验)** is needed, prefer bounded background work on immutable snapshots;
keep necessary safety checks immediate. Apply the
[validation-cost policy](docs/agent_implementation_workflow.md#validation-cost-and-optimistic-checking)
to runtime design and agent checks; pending checks are not passing evidence.

Use **Debug with Vulkan validation enabled for correctness checks** and
**RelWithDebInfo for performance measurements** (FPS, CPU/GPU frame time,
startup latency, and throughput). Rebuild the selected configuration before
measuring and launch its matching executable. Debug timings are diagnostic
evidence, not performance acceptance; label them explicitly when comparing
Debug overhead. Do not disable validation in the normal Debug build to claim
correctness or performance acceptance.

MSVC RelWithDebInfo builds launch the editor as a GUI application without a
console window. When showing the engine to the user, launch its GUI normally;
do not use `-WindowStyle Hidden` for the interactive engine window.
KimPeanutEngine is a visual application. Never launch its executable inside the sandbox,
including runtime validation and performance runs. The sandbox uses a private
desktop that the user cannot see. Always use the approved execution path outside
the sandbox for engine launches and verify the desktop is `Default`.
Verify `GetForegroundWindow()` equals the
GLFW window before claiming foreground focus; `SetForegroundWindow` can fail.
When focusing or closing it, select the process's `GLFW30` window;
`Process.MainWindowHandle` can identify an NVIDIA helper window instead.

Record the commit/working-tree state, build configuration, graphics API,
validation state, fixture/camera, viewport resolution, actual RT mode,
warm-up/residency state, and sample window with performance results. Verify
the active mode through Runtime stats: disabling path tracing may still leave
ray-query shadows active. Compare matched conditions and do not run builds or
tests concurrently with performance sampling.

Use `tools/kp.ps1` for targeted validation when possible. First map changed
files and targets to the tests that exercise their behavior. Before running
CTest, preview the selected set with `ctest -N` and confirm the count and names
are within that scope. Run affected tests and their direct contract/consumer
tests; do not run the full repository suite by default. A full build does not
by itself require full CTest.

Run the complete CTest suite only when the user or a repository task contract
explicitly requires it, or when the change spans the repository so broadly that
no defensible affected-test set exists. If a focused CTest selection is not
available, run the relevant test executable or explain the coverage gap. Keep
CI's complete suite unchanged. The standard targeted fallback is:

```powershell
cmake --build build --config Debug --target <affected-targets> -- /m:1
ctest --test-dir build -C Debug -N -R "<affected-test-pattern>"
ctest --test-dir build -C Debug -R "<affected-test-pattern>" --output-on-failure
```

Do not start concurrent CMake/MSBuild builds. If compilation is blocked by the environment, report the first environment error separately from source failures.

For runtime rendering changes, compilation is insufficient: validate through the
KimPeanutEngine MCP tools first. Use `engine_status()` and `connect_engine()` for
an existing runtime, or `launch_engine(mode="scene3d", build_configuration="Debug",
graphics_api=<api>, startup_level=<fixture>)` for a fresh correctness run. Use
the MCP command, stats, polling, and screenshot tools; captures must stay under
`save/screenshots/validation/`, end in `.png`, and preserve captures from other
tasks. Choose `RelWithDebInfo` for performance measurements or when showing the
engine to a user. Use direct JSON-lines IPC to `127.0.0.1:37373` only when the
MCP server/tools are unavailable, a required operation is not exposed, or the
transport itself is under investigation; state that fallback and why. Do not
access backend objects or scrape the Editor console. `KimPeanutCommand` alone
does not bootstrap Render.

### Shader Lab

For shader bugs, rendering quality changes and pass optimization, follow the
[Shader Lab agent workflow](docs/render/AGENTS.md#shader-lab-workflow).
Discover scene3d profiles with `render_capabilities()` before choosing one.
Use `launch_engine(render_profile=...)` and verify `render_check.verified`
on readiness. Recheck with `render_capabilities(live=True)` after warm-up
or pipeline changes. For attached engines, supply the expected `profile`.
Reproduce the symptom, identify the producing pass and use the smallest
supported test that preserves the failure. Use a controlled scene comparison
when the lab cannot isolate the pass. Verify the result in the original
scene and report visual quality separately from performance.

### Standalone Audio Player

Build `KimPeanutEngine`, then launch its visible GUI outside the sandbox with
`build/Debug/KimPeanutEngine.exe --mode audio-player --graphics-api vulkan --agent-port 37373`.
Verify that its `GLFW30` window is on the `Default` desktop before claiming
the user can see it. In the Library dock, choose an optional SRT, WebVTT, or
LRC subtitle, then use **ADD FILES** or enter an audio path and press
**QUEUE FILE**. Select the track in the playlist and press **Play** in Now
Playing. Subtitle paths must be inside the audio file's folder; leaving the
subtitle empty is valid. The player imports to session products under
`save/audio_player/` and does not modify source music files.

For agent-driven playback, use `execute_engine_command()` through MCP first,
then poll with `poll_engine_request()` or query `audio.status` until
`pending_imports` is zero. Use raw newline-delimited JSON IPC only if the MCP
tools are unavailable or cannot express the operation. The equivalent fallback
import request is:

```json
{"op":"execute","command":"audio.queue.import_file","arguments":{"path":"D:\\music\\example.mp3"}}
```

Add `"subtitle":"D:\\music\\example.lrc"` to the import arguments only
when a subtitle was selected. Through MCP, execute `audio.play` and then
`audio.status`; check `error` is empty, `state` is `playing`, and
`elapsed_seconds` advances. If using the IPC fallback, game-thread commands
return `pending`; poll the returned request ID with
`{"op":"poll","request_id":1}` or query `audio.status` until
`pending_imports` is zero. Then send:

```json
{"op":"execute","command":"audio.play","arguments":{}}
{"op":"execute","command":"audio.status","arguments":{}}
```

Check `error` is empty, `state` is playing, and `elapsed_seconds` advances.
Reimport by importing the same source path again or using **Reimport** in the Info dock. Capture the full
UI with `window.screenshot` into `save/screenshots/validation/*.png` and
poll its request ID. A moving cursor and initialized output device verify the
playback path, but cannot establish perceived audio quality.

## Documentation ownership

- Use the `modular-documentation` skill before creating, moving, splitting, or substantially reorganizing module documentation.
- `PLANS.md` describes durable module architecture; `TODO.md` is the roadmap and acceptance ledger.
- Stage designs belong in a module's `.plan/` directory.
- `.spec/specs/*.md` records objectives, scope, invariants, stages, acceptance, and validation.
- `.spec/journal/*.md` records dated investigation, implementation, validation, corrections, skipped checks, and remaining risks.
- `docs/status.md` summarizes current state and links to the detailed roadmap or journal. Do not turn it into an execution log.
- For large, paused, or risky work, follow [.spec/README.md](.spec/README.md) and keep the roadmap, spec, and journal separate.

## Completion report

Every implementation response must state:

1. What changed and why.
2. Files changed.
3. Architecture or ownership impact.
4. Validation commands and results.
5. Known blockers, unverified paths, and follow-up work.

Follow [the completion evidence template](docs/agent_completion_evidence.md). Do not claim runtime, resource-lifetime, or visual work is complete from compilation alone.

## Repository hygiene

- Do not modify vendored code under `third_party/` unless explicitly requested.
- Do not commit build directories, binaries, logs, or temporary captures.
- Runtime text logs are generated under `save/logs/`; keep them out of commits.
- Do not use destructive Git commands without explicit user instruction.
- Preserve unrelated uncommitted changes.
- Use conventional commit subjects: `<type>(<scope>): <imperative description>`.
- Keep source comments short and explain non-obvious reasons; put extended rationale in `docs/`.
