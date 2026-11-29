# C9 implementation — static command catalog

- Date: 2026-11-28; implementation in progress.
- Plan: [C9](../../docs/command/.plan/C9.md).
- Spec: [contract](../specs/command-static-catalog.md).

## Request and ownership decision

The user clarified that discovery must inspect source without launching the
engine or querying its command list, align with MCP, and use UE-style macro
declarations. The initial planning record was followed by explicit
authorization to implement C9. C8 remains reserved for optional Lua-defined
commands.

Operation: statically discover native command definitions and generate one
metadata model for native descriptors and offline agent/MCP consumption.
Candidates inspected: CommandDesc/CommandArgumentDesc, CommandRegistry built-ins
and registration, endpoint descriptor serialization, window/screenshot/stats/fog
providers, MCP bridge/server and its existing catalog. Chosen boundary: Runtime
owns meanings; a build tool parses provider-owned macro metadata; generated
helpers fill the existing descriptor and bind native callbacks; MCP reads JSON.
No service registration/execution or GPU work occurs during generation.

## Findings and references

- Direct descriptors, helper factories, argument-building helpers and array/loop
  registration all exist. Built-ins also insert entries directly. Matching only
  calls named Register would miss part of the catalog.
- The MCP JSON currently describes bridge tools/workflows; live list/describe
  still use the connected endpoint. It is not a native static command inventory.
- CMake uses Visual Studio 17 2022; build/compile_commands.json is absent. The
  proposed restricted grammar avoids introducing a compilation-database dependency.
- Read Epic's public UE 5.9 UHT documentation and the dated 2014 reflection
  explanation: annotated headers, standalone parsing and code generation are the
  transferable pattern. No private UE source was read.
- GitHub reference discovery searched libtooling/static-analysis descriptions,
  then libtooling README matches. Inspected LLVM's actual OptParser.td at
  llvmorg-18.1.8 (blob 7bbee1da643b8c47f020e02ed3bdf948d0f49ec1), including names,
  help, values and flags. Clang tooling and CMake documentation were also checked.
  Links and adopt/reject decisions are in the plan.

The earlier attempted live endpoint query found no listener. No live command
count was obtained; it is not used as static coverage evidence. No engine was
launched for this planning task. The KimPeanutEngine MCP tools were not present
in this chat's tool inventory.

## Preservation and checks

Existing command/MCP alignment edits in AGENTS.md, command API/usage/transport,
endpoint implementation, mcp files and their alignment journal were preserved.
Structural placement search over command ownership/providers passed before
editing; it supports but does not replace the ownership review.

Initial planning checks passed before implementation. See the implementation
evidence below for current builds and focused tests.

## Implementation authorization and progress

The user explicitly authorized implementation of C9, superseding the planning
record's prior no-implementation scope. Operation and acceptance: declare native
command metadata in provider-owned headers, parse without importing or running
native code, generate C++ descriptor binders plus a persistent deterministic
catalog, migrate production native registrations, then expose offline MCP
search/describe with build identity checks. Existing owners remain unchanged:
providers own handler captures and registration-token lifetimes, RuntimeCommand
owns validation/authorization/dispatch, and MCP owns the adapter. The live
endpoint on 37373 was not running during implementation; static coverage is the
acceptance evidence, not a live runtime command count.

Implemented: restricted tokenizer/parser, canonical model, generated descriptor
binders and catalog, deterministic atomic output, CMake incremental generation,
`--check` and a source-shape audit. Fifty-four definitions are migrated across
Runtime, Editor UI sessions, Audio Player, Signal Lab, TTS and Live2D. The
persistent MCP JSON is current but marks coverage incomplete and names remaining
Editor Panel, Editor Workspace, Panel and Terrain registration sites. MCP exposes an offline resource/search/describe path, caches
by catalog content identity, and reports source/coverage. The live endpoint has
an identity operation; older endpoints are represented as unknown and mismatches
are explicit in bridge status.

Validation: six parser/exporter tests, nine MCP tests and Python compile checks
passed. Debug builds passed for `RuntimeCommand`, migrated Runtime command
providers, `EditorUISessionLib`, `AudioPlayerMode`, `SignalLabMode`,
`TtsEditorMode` and `Live2DModule`. CommandRegistryTest was built and its eight
selected tests passed, including generated built-in metadata parity. No visual
engine launch was performed. The audit is
intentionally nonzero until all production native descriptor sites migrate;
remaining sites are in Editor Panel, Editor Workspace, Panel and Terrain Viewer.
Full C9 acceptance is still open.

## Module shard layout update

The user preferred module-owned command JSON files over one large catalog.
Metadata ownership remains with source modules: nested Runtime and feature
module directories map to their immediate owner; Runtime-root declarations map
by their module prefix; Editor declarations map to `editor`. The generator now emits `mcp/command/index.json` plus one shard per
module. The index carries the global definition hash, coverage and each shard's
SHA-256/count; MCP verifies the manifest and shards, then builds its existing
merged response. Offline search accepts a module filter. CMake tracks the index
and checked-in module shard filenames as generated outputs.

Regenerated 54 static definitions across 12 module shards;
`generate_catalog.py --check` passes with definition hash
`eea2e3375d3a4eb9d5a052da633f8c7e01cc44d27847d850090bce68d57f2dfa`.
Python syntax compilation and `git diff --check` pass. Tests were not run. The
four previously reported unresolved native provider sites remain unresolved.

## 2026-11-29 — Naming and domain registration inventory

Operation and acceptance: enumerate the currently identified native command
definitions, recommend hierarchical canonical names, and identify the owning
registration domains. This is documentation only; C9's name-preserving metadata
migration remains separate from applying the naming recommendations.

Inspected the offline catalog (54 definitions), all four unresolved provider
files, Runtime global Render/Level registration, Screenshot/Window capture,
Stats, Gameplay, Audio Player, TTS, Live2D and Editor providers. The four legacy
sites contain 20 commands: Editor Panel 3, Editor Workspace 8, Panel 3 and Terrain
Viewer 6. The resulting [inventory](../../docs/command/.plan/C9-naming.md) covers
74 native definitions, recommends 48 renames and retains 26 names. Dynamic
plugin/Lua registration and C++ reachability remain outside this source-shape
inventory; these counts do not describe one live runtime's installed set.

Placement decision: reuse subsystem providers and their service controllers.
Render should own rendering declarations, schemas, handlers and provider
registration; Window should own full-window capture. Runtime can retain PNG/path
policy and export services through injected neutral seams. Keep Stats and
Gameplay's existing focused bridges, Editor-owned UI/workspace adapters and
feature-module providers. Runtime composition attaches providers and supplies
host operations rather than parsing Render arguments. No generic replacement
provider or new shared state owner was introduced. No native dependency, token
lifetime or GPU resource ownership changed.

Documentation changes: added the complete inventory and migration constraints;
linked C9, the roadmap, architecture and module entry page. Corrected stale C9
"not implemented"/"proposed" summaries to match the existing partial implementation.
The screenshot split records compatibility for engine-window capture and the
existing Live2D host-output spelling. Root `shutdown`/`version` are examples of
future global commands, not counted as current definitions.

Validation (Level 0): a source comparison confirmed all 54 macro names and 20
legacy provider names appear exactly once, with 74 unique proposed canonical
names and 48 changes. Placement checks passed before and after editing using
`tools/agent/placement.ps1 -Paths engine/runtime/command,engine/runtime/screenshot,engine/runtime/window,engine/runtime/render_settings_command_provider.h,engine/runtime/runtime_global_context.cpp,engine/editor/ui/editor_workspace_command_provider.cpp -Pattern 'RegisterScreenshotCommands|RegisterHeightFogSettingsCommand|Bind_PathTraceSettings|RegisterEditorWorkspaceCommands'`.
`git diff --check` passed. The initial local-link checker mistook a C++ lambda
in a fenced example for a Markdown link; the corrected checker excluded fenced
code and all 34 local links resolved.
No builds, CTest, runtime listing or engine launches were needed. Native renames,
provider extraction, alias support and their runtime acceptance remain follow-up
work. Pre-existing MCP/startup working-tree changes were preserved.
