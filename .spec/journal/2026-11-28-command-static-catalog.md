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
