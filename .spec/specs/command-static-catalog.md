# C9 — Offline Command Catalog Contract

- Status: implemented; scoped verification passed 2026-11-29; originally authorized 2026-11-28.
- Owner: Runtime Command metadata; providers own handlers; MCP owns adaptation.
- Parent: [command roadmap](../../docs/command/TODO.md#c9--macro-declared-commands-and-offline-catalog).
- Design authority: [C9 plan](../../docs/command/.plan/C9.md).

## Objective

Generate persistent agent-readable native command metadata directly from
UE-style macro declarations, without engine startup or runtime command listing.
The same declaration model supplies Runtime descriptors and MCP discovery/schema.

## Scope and invariants

- Introduce a restricted declaration grammar and offline parser/exporters.
- Reuse CommandDesc/CommandArgumentDesc and the existing registry, handlers,
  authorization, lanes, tokens and async completion semantics.
- Generate a checked-in module index and one JSON shard per owning module, plus
  build-local native binding helpers.
- Keep provider lifetimes and application attachment in their existing owners.
- No Runtime dependency on MCP, Editor, feature handlers, Clang or GPU APIs.
- Distinguish static definitions, build inclusion, conditional registration and
  live readiness; record dynamic/unresolved coverage explicitly.
- Initial metadata migration preserves names, schemas, policy and lanes. The
  later [authorized naming/ownership migration](command-naming-ownership.md)
  supersedes the name-preservation constraint and documents the capture split.
- Offline discovery works without an executable, socket or registry construction.
- No full reflection system, dynamic script inference, hot native-code reload or
  implementation of the earlier C8 Lua-registration proposal.

## Stages and acceptance

The C9.1--C9.7 stages live in the plan. Do not duplicate their execution ledger.

- [x] Restricted grammar, deterministic parser/exporters and unsupported-input diagnostics implemented.
- [x] Generated bindings compile for Runtime, Signal Lab, TTS and Live2D providers.
- [x] Current native registrations migrated with accounted coverage; audit has no unresolved native sites.
- [x] MCP offline resource/search/describe use generated metadata; live commands remain live.
- [x] Incremental CMake generation, checked-in JSON freshness and compiled identity query implemented.
- [x] Focused native metadata contract tests and remaining provider migration/validation complete.

## Validation and risks

Parser fixtures and MCP offline consumer tests pass. Focused Debug builds pass
for Runtime providers, Signal Lab, TTS Editor and Live2D. No visual engine launch
was performed. Native production migration remains incomplete; `--audit` exits
nonzero and the checked-in catalog records unresolved sites. Live listing is
optional parity evidence, never a prerequisite for generation.

Risks include incomplete migration, unsupported macro expressions, condition
ambiguity, source/binary mismatch and accidental cross-module generated linkage.
These must fail or remain explicitly unresolved rather than produce a misleading
complete catalog. Pending checks cannot be reported as passing evidence.
