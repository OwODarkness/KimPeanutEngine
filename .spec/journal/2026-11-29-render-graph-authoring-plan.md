# Render graph modular agent authoring plan — 2026-11-29

## Request and baseline

The user identified the shared production JSON as slow to understand/edit/test
and requested a plan to improve that workflow. Baseline is a599624. Existing
MCP startup changes were already present and remain outside this task. This
update changes Markdown only; no feature, source split, command or runtime
behavior is implemented and no implementation goal is marked complete.

The accepted RG3 production migration is retained. Its single-file/default-root
and restart constraints remain current behavior, with agent authoring explicitly
open. New stage designs are [RG3.5](../../docs/render/render_graph/.plan/RG3.5.md)
and [RG3.6](../../docs/render/render_graph/.plan/RG3.6.md); RG4's existing lifecycle
plan now scopes candidates and test requests to a renderer/test context.

## Investigation and ownership decision

Operation: make a local pipeline edit discoverable and independently testable
while retaining one resolved graph and the current GPU/native ownership.
Acceptance for planning: identify source selection/composition, revision/cache,
agent query/test and publication work in concrete stages, with explicit current
versus proposed behavior, dependencies, owner paths and future validation gates.

Inspected existing owners/consumers:

- DeferredRendererInitInfo and ConfigureFramePlans select the required built-in
  FramePipeline; they receive no explicit caller-selected pipeline identity.
- PreparedRenderAssetCatalog and RenderAssetPreparer already hand immutable
  pipeline artifacts to Render, but built-in preparation requests the shared path.
- Data's declaration parser and Asset's pipeline loader currently parse one
  document; dependency requests support shader/material references. Public
  AssetManager APIs expose loading/cached identities but no pipeline-specific
  immutable source refresh/bundle transaction.
- Resource's pipeline processor retains the parsed document and dependency
  identities; Render's native catalog/compiler owns semantic port validation,
  lowering and callbacks. These are the seams to extend, not replace.
- KimPeanutPipeline supports catalog/whole-document validation and scene-frame
  compilation; it has no component index, impact query or recipe runner.
- R6/R7 validation tools contain reusable fixture, camera, history and comparison
  logic. Some use direct socket clients; new runtime control remains MCP-first.
  The small R7 level still references imported model/HDR assets, so availability
  and startup cost must be verified rather than assumed.

Placement choice: application/Runtime selects explicit roots; Asset owns file
resolution and immutable source revisions; Resource normalizes bundles; Render
owns typed fragment composition, graph-wide hazards and context-scoped candidate
state; Graphics keeps physical ownership/retirement. Reuse those owners and the
existing compiler. A textual include preprocessor, second scheduler, global
mutable active pipeline and an Editor-only reload route do not fit this flow.

Read-only ownership search:

```powershell
./tools/agent/placement.ps1 -Paths engine/runtime/asset/pipeline_loader.cpp,engine/runtime/core/resource/pipeline_processor.cpp,engine/runtime/render/render_graph/pipeline_compiler.cpp,engine/runtime/render/deferred_renderer.cpp,engine/runtime/render_asset_preparer.cpp -Pattern 'LoadPipelineAsset|PreparePipelineArtifact|CompileRenderFramePlan|FramePipeline|GetCompiledFramePlan'
```

Result: exit 0, structural checks passed. Output is in ignored
build/rg3-authoring-placement.log. Semantic ownership conclusions above are the
design decision; the script alone does not establish them.

## Reference evidence

Used the existing modular-documentation and engine-reference workflows. Read
the repository engine-reference index and the RG3/RG4/R3/Sakura design context.
Fresh GitHub MCP reads of Falcor MinimalPathTracer.py and RenderGraph.h used
commit `759aad033ff610fb0d82c74f7e0a508d0096d5f2`. The script's file blob SHA
was `83d1e835ea540169eb1c1299935cafdeba97dedf`.

The source demonstrates named graph construction, registered passes, port edges
and per-graph changes; it does not prove modular JSON or transactional rollback.
The reference/adaptation boundary is recorded in
[references.md](../../docs/render/render_graph/references.md#modular-authoring-follow-up-2026-11-29).
No reference code was copied.

## Plan recorded

RG3.5 defines explicit context selection, a proposed v2 typed fragment contract,
Asset dependency closure/source refresh, namespaced lowering with provenance and
a staged SSAO/TAA-first production extraction. One resolved graph remains the
authority; feature files own internals and application roots own composition.

RG3.6 defines an offline source/interface/consumer index, native parameter impact
metadata, revision-aware caching and optimistic checks with bounded necessary
full validation. Structural edits still require complete assembled hazard checks.
It specifies focused recipes and a candidate-tagged warm CLI/MCP workflow, with
measurable latency goals clearly labeled as proposed rather than observed gains.

RG4 retains responsibility for GPU preflight, isolated exports/history/AS state,
trial, explicit persistence/restoration and serial-safe retirement. Begin with a
safe stateless trial, then extend to stateful TAA/PT edits; file splitting or a
scalar parameter change does not waive those requirements.

The graph overview/architecture/roadmap, Render roadmap, RG3 spec and project
status link to these focused plans. No parallel overview or duplicate execution
plan was created. Implementation is future work, starting with root selection
and the modular pilot, then focused offline tooling and RG4 live trials.

## Validation and limits

Validation level 0: Markdown links/anchors, examples, roadmap/spec alignment and
changed-line whitespace. C++ builds, CTest and engine launches are unnecessary
for this planning-only update and were not run. Existing production runtime/test
evidence remains attached to its own implementation revision.

Unverified design targets include source-index/certificate cost, recipe asset
availability, warm edit latency and native isolation/resource budgets. They are
implementation acceptance work, not results of this planning task. The plan does
not claim live reload, sub-resolution compatibility, multi-view Editor support,
or independent scheduling across fragment boundaries currently exists.

Final checks: build/rg3-authoring-doc-check.py checked the 12 task-owned Markdown
files and parsed two fenced JSON examples. All new/touched local links and
anchors passed; five inherited anchor warnings in older Render/status links were
confirmed present in HEAD and left untouched. The first broad checker treated
those inherited warnings as failures; it was narrowed to distinguish changed
links from existing unrelated targets. `git diff --check` passed. The working
tree review confirms this task changed Markdown only and preserved the seven
existing MCP/startup changes. No runtime/source validation was repeated.
