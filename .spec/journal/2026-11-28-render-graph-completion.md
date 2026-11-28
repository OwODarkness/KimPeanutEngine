# Render Graph Completion Analysis and Planning

- Status: complete for Markdown deliverables; runtime implementation proposed.
- Date: 2026-11-28.
- Spec: [render-graph-completion](../specs/render-graph-completion.md).
- Parent TODO: [graph roadmap](../../docs/render/render_graph/TODO.md).
- Entry: [overview](../../docs/render/render_graph/overview.md).

## What was done

Recorded the preceding source audit in RG0, replaced the obsolete graph overview,
and defined eight component plans: core, inspection, declaration, activation,
draw scheduling, clustered lighting, strategies and integrated acceptance.
The overview describes the three user goals and component relationships; concrete
steps and exits remain in linked plans.

Inspected existing graph/Render documentation, R5 ownership plans, Asset registry/
loaders, draw/submission owners and common binding/command contracts. Pinned
Falcor and Filament source informed external composition and light assignment;
the existing Sakura study remains the foundation reference.

## Ownership and reuse

The documentation reuses the existing graph directory and module navigation.
Proposals extend current graph/pass/draw/lighting owners, keep Asset/Resource
loading separate and use Runtime's command transport. No executable source,
shader, schema artifact, target dependency, native skill or GPU lifetime changed.

The initial unrelated working tree contained Editor semantic-snapshot/workspace
changes and Audio Player changes. They were preserved. Baseline: `6c66fda`.

## Validation

Required level: L0. Pre-edit placement evidence passed with zero source files;
the documentation-only check cannot prove source architecture or lifetime safety.

Final local-link/anchor validation, navigation checks, Markdown-only diff review,
placement recheck and `git diff --check` are recorded in the checkpoint below.
No C++ build, tests, engine launch or performance sampling is required for these
Markdown-only edits. Earlier 49/49 graph tests and 1,024-variant CPU probes are
attributed in RG0 as evidence from the preceding audit, not rerun here.

## Remaining work and risks

All RG1--RG8 implementation exits remain open. New commands, schemas, pass catalog,
transactional reload, instancing and clustering are proposed interfaces. Storage
and compute contracts require real Graphics changes. Recovery must isolate
mutable candidate state. Existing R5/R6/R7 acceptance is not closed by this plan.
No performance gain or GPU correctness is newly claimed.

## Documentation validation checkpoint — 2026-11-28

- Scope: 20 Markdown files (12 new, eight updated); no executable/source changes
  made by this task. Unrelated working changes remain outside this scope.
- Placement recheck: PASS, zero scoped source files; existing Render/draw/light
  owner searches reviewed. No dependency or lifetime change is implemented.
- Local target/anchor audit: all new links resolve. Five inherited anchor errors
  were found in `docs/render/TODO.md` (three) and `docs/status.md` (two). Their
  hrefs and target headings predate this task; preserve them as unrelated
  documentation debt rather than expanding the render-graph planning scope.
- Final inline Python audit: PASS across 20 scoped Markdown files and 764 local
  references, including source-line bounds; zero new link/content issues.
  All eight plans link from the overview and contain status, validation and risks.
- `git diff --check`: PASS. Git's LF-to-CRLF notices are normalization notices,
  not whitespace-check failures.
- Content review: all eight overview components have a concrete linked plan;
  interfaces and command examples are labeled proposed; overview stays at
  architecture level. Historical R3 records and outstanding R5/R6/R7 acceptance
  are retained explicitly.
- NOT RUN: builds, CTest, GUI/runtime capture and performance sampling. This
  Markdown-only task requires L0; earlier audit evidence is attributed in RG0.

## Clarification — automatic measurement, 2026-11-28

The user clarified that measurement must be integrated with the graph and extend
automatically, beyond fixing existing profiler rows. Source inspection found
executor timing hooks but fixed Render IDs/arrays, startup-only GPU registration,
manual CPU/draw attribution and duplicated inspector/total lists. RG0-F9 records
that architecture gap; RG2.0 plans a graph-derived measurement catalog, generic
lifecycle/CPU/native-work/resource observations, generation-safe query mappings,
custom typed metrics and shared consumer aggregation.

Overview, architecture, roadmap, spec and RG8 now require the decisive test:
add/repeat/reorder/remove a registered pass through declarations and observe all
measurement consumers extend without profiler code changes. This follow-up
changes Markdown only; no profiler/runtime fix, build or launch was performed.

Follow-up L0 validation: eight Markdown files and 152 local references checked,
zero link/anchor/content issues. Source-line bounds, placement pre/post checks
and `git diff --check` passed; no source ownership or dependency changes.
