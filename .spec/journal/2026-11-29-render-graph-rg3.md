# RG3 investigation and implementation — 2026-11-29

Baseline: 6d366f7 (console fix committed), RG2 at 9c4ed67. Pending MCP startup
work is unrelated and preserved. The visible user engine is rebuilt RelWithDebInfo.

## Ownership gate

Operation: load, prepare and semantically compile external pipeline composition
without file access or GPU work in Render. Inspected Data, AssetTypeRegistry,
AssetManager loaders/dependency lifecycle, ResourcePipeline, RenderAssetPreparer,
PreparedRenderAssetCatalog, fixed declarations, RenderGraphBuilder/Executor and
RG2 metadata/inspection. Reuse their existing boundaries rather than add a global
pipeline manager or second scheduler.

Data is the existing neutral CPU DTO owner, below Asset and Resource. Add focused
pipeline source/artifact contracts there. Asset owns the .renderpipeline loader;
Resource owns artifact preparation. Render owns registered native contracts and
explicit typed lowering. Preparation/catalogs are immutable; instance callbacks
own their local native state, never loaders. Source paths are provenance only.

The current native renderer still binds many pass inputs by fixed frame-resource
roles and singleton pass state. Moving its authored list verbatim into JSON would
not support safe reconnection or repeated instances. Establish the typed boundary
first and retain a bounded, documented production migration gate; do not claim a
fixture path replaces production composition or supplies RG4 transaction safety.

## Reference evidence

Re-read actual Falcor scripts/MinimalPathTracer.py through GitHub MCP at
759aad033ff610fb0d82c74f7e0a508d0096d5f2. It creates registered pass types with
parameters, connects named ports and marks an output. Adopt the separation of
native contracts from composition. Use strict bounded JSON, explicit resource
versions and Asset/Resource preparation here; do not copy Python execution or
assume mutable graph APIs provide safe candidate publication. No source imported.

## Implemented initial slice

- Data owns a strict version-one parser and neutral source/artifact DTOs. It
  rejects unknown/duplicate fields, duplicate instances, invalid scalar values,
  resource/extent/size bounds and unbounded predicate/source nesting. Source
  positions use JSON pointers; syntax errors retain the JSON parser diagnostic.
- Asset registers append-only type 9 and a stateless parallel loader for
  .renderpipeline. The loader stages its result and requests typed relative
  shader-program/material dependencies through AssetManager. No Render include
  enters Asset or Data. Legacy extension routing recognizes the new type too.
- Resource prepares an immutable normalized artifact with deterministic source/
  dependency fingerprints. AssetID generation is an identity, not content proof;
  unavailable dependency content revisions remain absent. RenderAssetPreparer
  and PreparedRenderAssetCatalog retain artifacts and validate dependency identity,
  declared type and generation. Existing built-in requirements are unchanged.
- NativePipelinePassCatalog owns typed ports, parameter bounds/defaults, native
  access/stage/attachment promises, ABI versions, capabilities and factory metadata.
  Lowering resolves explicit handles/versions, forward references, predicates,
  disabled-producer fallbacks, same-resource preserving lineage and exports into
  the existing graph. Compilation invokes no execution/preparation factory.
- Explicit post-validation instantiation creates per-instance closures atomically
  and reuses them on repeated calls. Checked execution and custom observations use
  the existing executor/recorder contracts. JSON-pointer provenance and parameter
  configuration fingerprints flow into RG2 inspection; parameter changes separate
  observation windows. No GPU objects or backend types enter source DTOs.
- KimPeanutPipeline performs GPU-free validation and exports structured errors/
  inspection. Its initial tone-map contract is metadata-only and reports
  can_instantiate=false. The loadable fixture has no unsupported exposure property.
  Production declarations and native singleton owners remain on the existing path.

New dependencies: Data privately links the already-used NlohmannJson target;
Render already had that private dependency. The CLI links Render/Resource and
copies the existing Assimp runtime dependency beside its executable. This adds
no Asset-to-Render cycle, production worker thread or GPU-resource lifetime.

## Validation and corrections

Validation level: affected dependency/consumer closure (Level 4), with CPU-only
source compilation and fake-recorder checked execution. No native rendering
algorithm, pipeline selection or production frame lifecycle changed; no live
source activation or performance claim is inferred from these checks. The user's
existing RelWithDebInfo Vulkan engine (PID 10484) was left running untouched.

Executed sequential builds:

```powershell
cmake --build build --config Debug --target RenderPipelineTest RenderAssetPreparerTest RenderPassScheduleTest RenderGraphTest AssetUnitTest KimPeanutPipeline KimPeanutEngine -- /m:1
cmake --build build --config Debug --target RenderPipelineTest RenderAssetPreparerTest RenderPassScheduleTest KimPeanutPipeline KimPeanutEngine -- /m:1
cmake --build build --config Debug --target KimPeanutPipeline -- /m:1
```

All passed. Final build logs: build/rg3-{debug-build,final-debug-build,tool-build}.log.
The last tool-only build incorporated the CLI's runtime-DLL packaging rule. No
parallel CMake/MSBuild builds, full CTest suite or performance sampling were run.

Previewed and ran 53 cases with this explicit affected set:

```powershell
ctest --test-dir build -C Debug -N -R '^(PipelineSourceTest|PipelineAssetTest|PipelineCompilerTest|PreparedRenderAssetCatalogTest|RenderAssetPreparerTest|AssetContractBaselineTest|RenderGraphObservation|RenderGraphInspection|RenderProfileWindow)\.'
ctest --test-dir build -C Debug -R '^(PipelineSourceTest|PipelineAssetTest|PipelineCompilerTest|PreparedRenderAssetCatalogTest|RenderAssetPreparerTest|AssetContractBaselineTest|RenderGraphObservation|RenderGraphInspection|RenderProfileWindow)\.' --output-on-failure
```

52/53 passed initially. The repeated-instance test attempted its second frame
without closing the executor's first frame/lease scope. Corrected the fixture to
call Abort after inspecting each finalized frame; no executor behavior changed.
Rebuilt RenderPipelineTest, previewed the single affected case and reran it:
1/1 passed (build/rg3-execution-test-result.log). The other 52 unchanged cases
retain passing evidence. Total unique affected coverage is 53, not 54.

Covered real registered asset loading; canonical normalization and dependency
availability; bad schema/ABI/ports/parameters/provider/format; bounds; disabled
definitions/fallbacks; cycles; forward connections; explicit preserving writes;
factory-before-validation exclusion; default/numeric parameter normalization;
relevant/irrelevant compatibility inputs; independent repeated-instance state;
checked frame execution; automatic custom metrics; source-field export; existing
observation retention/window behavior; prepared catalog dependency/lifetime checks;
and built-in AssetType/extension compatibility.

## Same-executable source-edit evidence

Ran the validator for the packaged fixture, a source-only added preview pass with
a separate transient output, and a misspelled input port. No C++ build occurred
between these edits/runs. Both valid files passed; the bad port returned exit 1
with pointer /passes/0/inputs/typo. Reports are explicitly validation_only=true
and production_authority=false. The compiled catalog still reports tone-map
can_instantiate=false, so no running renderer integration is implied.

- Executable SHA-256 before/after:
  f485f4b1fa22e8ba27a9bc8469bfcfe80eb19ea4b92b896d780c9ff756416bd4.
- Authored/inspected passes: 1 -> 2.
- Artifact fingerprints: 59f6da5bd2f3d316 -> e2e63be0889265c0.
- Compatibility fingerprints: 528eff467a9053bf -> a4351e50296b2798.
- Evidence: build/rg3-cli-evidence.json; edited fixture under build/ only.

These prove external CPU composition without recompilation, not image parity,
GPU execution, same-process activation or rollback. The latter remain the RG3
production migration/RG4 gates.

## Final review and remaining work

Final ownership/placement checks passed on changed and new engine sources with
ParsePipelineDocument|PreparePipelineArtifact|NativePipelinePassCatalog|
CompilePipelineArtifact|GetPipeline (build/rg3-placement-final.log). Compiler state
is local to a lowering operation; catalogs/artifacts are immutable snapshots;
factory closures retain their contract and instance state. Existing graph,
bindings, checked recorder, Asset loader and prepared-catalog owners are reused.
No shared mutable pipeline manager or parallel execution scheduler was added.

Native command catalog check/audit passed unchanged: 80 definitions, zero
unresolved sites, definition hash 80608ddc380b17e008a6e28f7ede735f2217da7eacdd9c3ebe5dcd0f4c2f4c08.
There are no new engine commands or MCP changes in this slice. Pending MCP startup
work is preserved; its files were neither staged nor modified for RG3.

RG3 is still in progress. Required follow-up: migrate the full native catalog's
fixed-role/frame-context and state ownership, add raster/hybrid/PT/capture/history
parity, make packaged data the only production composition authority, and complete
buffer/AS output authoring and precise authored-field witnesses for graph-level
constraint failures. Dependency shader/content ABI revisions need actual provider
evidence. RG4 owns physical candidate preparation, coherent runtime activation,
last-good recovery and retirement. Those paths are unverified here; the existing
production graph remains unchanged. No RG3 stage-exit checkbox is closed.

## Final cost-policy and report corrections

Removed a redundant reparse from Resource preparation. Its input contract is the
validated immutable document produced by ParsePipelineDocument; native callers
must create a new parsed document for changed source rather than mutate retained
data. Resource reuses that exact snapshot and performs its dependency/identity
checks and fingerprinting once. No new worker or per-frame validator was added.
Rebuilt the affected targets/Debug engine (build/rg3-preparation-reuse-build.log),
previewed the 23 affected pipeline/preparer/catalog cases and ran them: 23/23
passed in 1.58 seconds. The other 30 unchanged cases retain earlier evidence.

An additional invalid-source CLI check caught existing subsystem logs preceding
the JSON report on stdout. The CLI now reserves stdout for reports and routes
subsystem cout output to stderr within its own process; Logger/engine policy was
not changed. Rebuilt only KimPeanutPipeline and repeated the source-edit/report
checks. Final evidence: build/rg3-cli-evidence-final.json. Both valid graphs still
pass (1 -> 2 passes); invalid native port and invalid source field return exit 1
with /passes/0/inputs/typo and /typo respectively. All stdout reports parse directly
as JSON. Final unchanged-between-edits executable SHA-256:
36d351e1de179719747f8616826b1c02a002a18732bb7f0585a2e21f9da54693.
Artifact and compatibility fingerprints above remain unchanged. The earlier
f485f4b1 executable proof is retained as historical evidence, not the final binary.

Final placement was repeated after these corrections and passed. Source/code
changes stopped before the final documentation review; no additional native tests
were repeated for documentation-only changes.

## Changed-file manifest

### Native implementation and affected tests

- [engine/runtime/asset/CMakeLists.txt](../../engine/runtime/asset/CMakeLists.txt)
- [engine/runtime/asset/asset_manager.cpp](../../engine/runtime/asset/asset_manager.cpp)
- [engine/runtime/asset/common.h](../../engine/runtime/asset/common.h)
- [engine/runtime/asset/pipeline.h](../../engine/runtime/asset/pipeline.h)
- [engine/runtime/asset/pipeline_loader.cpp](../../engine/runtime/asset/pipeline_loader.cpp)
- [engine/runtime/asset/pipeline_loader.h](../../engine/runtime/asset/pipeline_loader.h)
- [engine/runtime/asset/utility.h](../../engine/runtime/asset/utility.h)
- [engine/runtime/core/data/CMakeLists.txt](../../engine/runtime/core/data/CMakeLists.txt)
- [engine/runtime/core/data/pipeline_declaration.cpp](../../engine/runtime/core/data/pipeline_declaration.cpp)
- [engine/runtime/core/data/pipeline_declaration.h](../../engine/runtime/core/data/pipeline_declaration.h)
- [engine/runtime/core/resource/CMakeLists.txt](../../engine/runtime/core/resource/CMakeLists.txt)
- [engine/runtime/core/resource/pipeline_processor.cpp](../../engine/runtime/core/resource/pipeline_processor.cpp)
- [engine/runtime/core/resource/pipeline_processor.h](../../engine/runtime/core/resource/pipeline_processor.h)
- [engine/runtime/render/CMakeLists.txt](../../engine/runtime/render/CMakeLists.txt)
- [engine/runtime/render/passes/tone_map_pipeline_contract.cpp](../../engine/runtime/render/passes/tone_map_pipeline_contract.cpp)
- [engine/runtime/render/passes/tone_map_pipeline_contract.h](../../engine/runtime/render/passes/tone_map_pipeline_contract.h)
- [engine/runtime/render/pipeline_validate_main.cpp](../../engine/runtime/render/pipeline_validate_main.cpp)
- [engine/runtime/render/prepared_render_asset_catalog.cpp](../../engine/runtime/render/prepared_render_asset_catalog.cpp)
- [engine/runtime/render/prepared_render_asset_catalog.h](../../engine/runtime/render/prepared_render_asset_catalog.h)
- [engine/runtime/render/render_graph/pipeline_compiler.cpp](../../engine/runtime/render/render_graph/pipeline_compiler.cpp)
- [engine/runtime/render/render_graph/pipeline_compiler.h](../../engine/runtime/render/render_graph/pipeline_compiler.h)
- [engine/runtime/render/render_graph/render_graph_inspection.cpp](../../engine/runtime/render/render_graph/render_graph_inspection.cpp)
- [engine/runtime/render/render_graph/render_graph_observation.cpp](../../engine/runtime/render/render_graph/render_graph_observation.cpp)
- [engine/runtime/render/render_graph/render_graph_observation.h](../../engine/runtime/render/render_graph/render_graph_observation.h)
- [engine/runtime/render/render_graph/render_graph_observation_types.h](../../engine/runtime/render/render_graph/render_graph_observation_types.h)
- [engine/runtime/render_asset_preparer.cpp](../../engine/runtime/render_asset_preparer.cpp)
- [engine/test/unit/asset/asset_contract_baseline_test.cpp](../../engine/test/unit/asset/asset_contract_baseline_test.cpp)
- [engine/test/unit/render/CMakeLists.txt](../../engine/test/unit/render/CMakeLists.txt)
- [engine/test/unit/render/pipeline_compiler_test.cpp](../../engine/test/unit/render/pipeline_compiler_test.cpp)
- [engine/test/unit/render/prepared_render_asset_catalog_test.cpp](../../engine/test/unit/render/prepared_render_asset_catalog_test.cpp)
- [engine/test/unit/runtime/render_asset_preparer_test.cpp](../../engine/test/unit/runtime/render_asset_preparer_test.cpp)

### Plan, checkpoint and evidence

- [.spec/specs/render-graph-rg3.md](../../.spec/specs/render-graph-rg3.md)
- [.spec/journal/2026-11-29-render-graph-rg3.md](../../.spec/journal/2026-11-29-render-graph-rg3.md)
- [docs/render/render_graph/.plan/RG3.md](../../docs/render/render_graph/.plan/RG3.md)
- [docs/render/render_graph/.review/RG3.md](../../docs/render/render_graph/.review/RG3.md)
- [docs/render/render_graph/PLANS.md](../../docs/render/render_graph/PLANS.md)
- [docs/render/render_graph/TODO.md](../../docs/render/render_graph/TODO.md)
- [docs/render/render_graph/overview.md](../../docs/render/render_graph/overview.md)
- [docs/render/TODO.md](../../docs/render/TODO.md)
- [docs/status.md](../../docs/status.md)
- [docs/asset/asset_module.md](../../docs/asset/asset_module.md)

### Loadable source fixture

- [resouce/pipeline/tone_map_fixture.renderpipeline](../../resouce/pipeline/tone_map_fixture.renderpipeline)


Final changed-line whitespace checks, new-file final-newline/trailing-space checks
and touched Markdown link resolution passed. Pre-existing whitespace outside the
diff was left unchanged. Only documentation changed after final validation.
