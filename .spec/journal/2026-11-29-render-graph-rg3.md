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

## Production migration continuation

User explicitly authorized migrating raster/PT and making the external source
the single production authority. Baseline commit is dbf62f4; the seven existing
MCP/startup working changes are preserved. Validation level 3: native resource
binding and visible rendering need runtime evidence, not compilation alone.

### Placement and implementation

Inspected the old AuthoredEntries/CompileRenderFramePlan, generic compiler,
RenderAssetPreparer, physical bindings and native history owners. Extended the
existing Data parser, Resource artifact handoff, native Render catalog and frame
adapter. No Render file I/O or Asset-to-Render dependency was added. The packaged
source is `asset/pipeline/production.renderpipeline`; `.gitignore` explicitly
retains it. Built-in preparation requires the asset, without a C++ fallback.

The former C++ topology and condition/edge wiring are removed. The native catalog
describes access/layout/provider invariants and owner capacity. Renderer callbacks
reuse ShadowPass, SceneDrawRecorder, SSAO, Lighting, Fog, TAA, PathTracingPass and
RayTracingScene. Their Graphics-owned GPU objects, history commit and submission
retirement paths remain with those owners. Scoped legacy argument adapters use
resolved typed ports and propagate violations to the original checked context.
Stateless tone-map/SSAO instances share cached GPU programs and have separate
resolved bindings; stateful frame/history types reject duplicate enabled owners.

Transient descriptions and keys come from the compiled source, without a fixed
transient enum. Presentation/capture consume matching declared exports. PT/TAA
history ports require their actual ping-pong providers; history/geometry/instance
imports reject writes. The renderer caches a variant after first compile and
instantiation. Source edits activate on restart; RG4 in-process publication is
still separate. TAA history_weight_scale (0–1) reaches its uniform through the
native callback, with default 1 preserving the Render setting.

Placement evidence before edits: `tools/agent/placement.ps1 -Paths
engine/runtime/render/render_pass_declaration.cpp,
engine/runtime/render/render_graph/pipeline_compiler.cpp,
engine/runtime/render_asset_preparer.cpp -Pattern
'CompileRenderFramePlan|CompilePipelineArtifact|GetBuiltInRenderAssetRequirements'`.
Result: exit 0, saved in build/rg3-production-placement-before.log.

### Baseline provenance and corrections

Before deleting the old topology, an isolated temporary test compiled the
dbf62f4 declaration for all 1,024 condition combinations. It serialized each live
native pass's resource roles, accesses, usage/stage, attachment scopes/operation,
owner, terminal and failure policy. The original detailed oracle is ignored
build/rg3-legacy-semantics.json. Its per-variant canonical FNV fingerprints are
tracked in the production_legacy_access_hashes.json test fixture. This oracle
checks native access/selection parity, not pixel equivalence or all edge kinds.
New source-route/lineage and runtime checks provide separate evidence.

Initial build exposed an extraction-brace error, then direct TAA unit callers
needed the new explicit history argument; both were corrected. Initial parity
checks found a source-generation rename had incorrectly renamed PT provider IDs;
the providers were restored. The next comparison found diagnostic terminal
reads had changed stage from native/default None to Fragment; the contract now
preserves the baseline stage. These failed attempts are retained in build logs.

Validation is in progress; final commands/results and remaining limits follow.

### Final scoped results

Build commands (sequential MSBuild, `/m:1`):

```powershell
cmake --build build --config Debug --target KimPeanutEngine RenderGraphTest RenderPipelineTest RenderAssetPreparerTest RenderPassScheduleTest RenderSystemTest KimPeanutPipeline -- /m:1
cmake --build build --config Debug --target KimPeanutEngine RenderSystemTest RenderPassScheduleTest -- /m:1
cmake --build build --config Debug --target RenderGraphTest -- /m:1
cmake --build build --config Debug --target KimPeanutPipeline -- /m:1
```

Final affected targets built successfully. Earlier attempts and corrections are
retained in build/rg3-production-debug-build*.log; final consumer, guard and CLI
build logs use rg3-production-consumer-fix-build.log,
rg3-production-guard-build.log and rg3-production-cli-final-build-2.log. Removing
the fixture-only CLI contract also required adding its direct compiler include;
the first CLI alignment build failed on that missing include and the next passed.

The selected 135 tests were previewed with `ctest -N`, then run with:

```powershell
ctest --test-dir build -C Debug -R '^(Pipeline(Source|Asset|Compiler)Test|RenderGraph[^.]*|RenderSystem(Lifecycle|Environment)Test|DeferredRendererTest|PathTracingPassTest|TemporalAaPassTest|PreparedRenderAssetCatalogTest|RenderAssetPreparerTest)\.' --output-on-failure
```

Initial result: 133/135 passed. Catalog's dependency-failure fixture indexed the
new built-in pipeline (which has no dependencies), causing an out-of-bounds
failure; it now targets the intended custom record. The viewport test required
its persistent exported import before the first frame. Export lookup now borrows
that declared persistent provider, while transient exports remain unavailable
outside their active lease. Both were corrected. The previewed 24-case consumer
rerun passed 24/24 (catalog failure case, RenderSystemLifecycleTest and TAA).
The extended owner/layout/read-only/history-provider guard passed 1/1; the
updated production-contract fixture's native Asset load passed 1/1.

All 135 unique cases therefore have passing evidence. The 1,024-variant native
access/selection oracle passed in 67.60 seconds in Debug. It is an offline test;
runtime caches selected variants after first validation/instantiation. Its result
was reused after changes limited to persistent export borrowing, test fixtures,
CLI discovery and documentation; no topology/access lowering changed afterwards.
No full CTest suite was run. Logs: rg3-production-test-{preview,results}.log,
rg3-production-consumer-retest-{preview,results}.log,
rg3-production-guard-{preview,results}.log and
rg3-production-fixture-{preview,results}.log under ignored build/.

The final CLI --catalog exposes exactly 17 production contracts, with factories
absent for GPU-free validation. The old extra bare tone-map fixture type was
removed from CLI discovery; the example now selects the production raster type
and its required selection input. Raster, hybrid, PT and the single-pass fixture
all return valid JSON/exit 0. An invalid production output returns exit 1 with
`/passes/0/outputs/typo`. Reports are in build/rg3-production-cli-*.json,
rg3-production-native-catalog.json and rg3-production-invalid-result.json.

### Runtime and source-only production proof

All launches used MCP outside the sandbox on the visible Default desktop, Debug
with standard Vulkan validation enabled, Vulkan/OpenGL, canonical Sponza, its
fixture camera (about 10.8074, 1.5922, 0), viewport 1201×661, completed residency.
These are correctness/observability checks, not performance acceptance. No
Release performance sample was taken. The engine was stopped after validation.

- Vulkan PID 2480, GLFW30 HWND 3213926: PT beauty rendered and inspection used
  production JSON source pointers. Frame 1117 reported active PT and 198 samples.
  Injected dispatch rejection was retained at frame 1498; later PT accumulation
  recovered (602 samples by frame 1521). Raster then reported PT=false, ray query
  shadows=false, TAA/SSAO=true and successful graph observations. Hybrid plus fog
  reported ray query=true, fog=true and executed TAA/fog. Captures cover beauty,
  world normals and fog transmittance. PT/raster/normal images were inspected.
- The unchanged Debug executable SHA-256 was
  `9f1bef9053dd7581dfe1a8ee8f5ddcb445638e5fb00364fb1d86fe6bc69a604c`.
  The source-only candidate added an R8 frame-relative AO resource and an
  `agent_ssao_probe` instance of render.ssao_estimate, connected lighting's AO
  input to it, and set TAA history_weight_scale=0.5. Restart PID 13276 used the
  same executable with --disable-path-tracing. Mode/settings were aligned to
  raster, no ray-query shadows and no fog. The graph hash changed from
  `976ac38357859a20` to `2f58a3caf2a8576f`; definitions increased 17→18. The new
  pass executed one draw and exposed CPU/work and available GPU timing (frame
  1609); TAA executed with configuration fingerprint `d872386d046367bc`.
  No profiler list or engine code was edited for the new instance. The image
  rendered successfully and the executable hash was checked again unchanged.
  The candidate source was restored byte-for-byte from the pre-edit copy.
- The first candidate configure/capture requests timed out while the window was
  not foreground; immediate graph snapshots remained available. Focusing the
  verified Default-desktop GLFW window resumed frame progress, GPU results and
  capture. No claim of foreground was made from SetForegroundWindow alone;
  equality was verified for the Vulkan candidate. Final capture has the `-1`
  suffix because the earlier pending capture later completed as well.
- OpenGL PID 30384, GLFW30 HWND 3737106: frame 4096 reported deferred, PT=false,
  ray query=false, TAA/SSAO=true and no required graph failure. Frame 4561's
  observation succeeded and restored hash `976ac38357859a20`. Raster and normal
  captures exported; raster image was inspected. The window was visible on
  Default; foreground focus was not claimed for the failed focus attempt.

MCP startup sessions/log prefixes:
`mcp-engine-20261129T064458.508921Z`,
`mcp-engine-20261129T064846.327411Z`,
`mcp-engine-20261129T065334.833755Z`. No VUID/validation-error message was found in
their captured stdout/stderr. There is a transient-pool second-target warning
when more than one live resource uses the same storage description; no backend
pool policy was changed. The dedicated typed screenshot MCP tool still selected
an obsolete command alias, so canonical render.screenshot was used through MCP's
generic command tool. No raw IPC or Editor-console scraping was used.

Ignored evidence includes build/rg3-production-runtime-evidence.json and
rg3-production-opengl-evidence.json. PNGs remain under
save/screenshots/validation/rg3-production-*.png (Vulkan PT/raster/normal/fog,
source-edit/source-edit-1, OpenGL raster/normal). Captures/logs are not commit data.

### Final ownership review and limits

Final placement scan passed structural checks; the semantic diff review confirms
that native algorithms and GPU ownership remain with existing pass/Graphics
owners. Scope adapters borrow immutable per-instance bindings for one callback;
violations propagate to the checked parent. Histories keep their submission
commit contract, and pool-owned transients keep the existing executor lease
retirement. No native backend types, new worker, GPU wait or shared mutable bag
were added. Frame conditions are input facts/cache keys, not C++ composition.

Unchanged evidence was reused. Full CTest, Release performance acceptance,
additional scene fixtures and interactive inspector UI automation were skipped:
the change has a defensible affected-test set, performance is outside this task,
and the computer-use helper remains unavailable in this environment. Dynamic
inspection data, captures and native UI consumers supply scoped evidence.
Remaining work is precise source-edge witnesses for every graph error, complete
shader/content ABI provenance, general transient-buffer allocation and RG4 live
candidate preflight/publication/rollback/retirement. Restart activation is proven;
transactional live reload is not claimed.

### Final consumer alignment and lease check

The final review tightened offline scene validation: explicit raster/hybrid/PT
modes use CompileRenderFramePlan, including presentation/export requirements,
without compiling the graph twice. Generic fixtures retain typed_graph scope.
Source-field pointers now survive the frame adapter's diagnostic translation.
The final scene CLI passed all three modes and rejected a missing presentation
terminal with `/passes` and scene_frame scope. This diagnostic-only plumbing
followed the earlier runtime checks; valid graph lowering was unchanged.

The public RenderSystem scene-view getter now also uses the declared export.
Its former target getter could return the fixed SceneColor after a transient
export's lease ended. A new lifecycle case checks unavailable before acquisition,
valid during recording, and unavailable after release. It initially exposed a
fake-backend modeling gap: pooled target extents were not stored, so querying
its view threw an unordered_map exception. The existing fake backend now stores
that extent on acquisition; no real Graphics backend changed. The rebuilt
RenderSystemTest's previewed lifecycle/TAA selection passed 24/24, including the
new case. This brings unique affected passing evidence to 136 cases.

A final Debug Vulkan launch (PID 27432, GLFW30 HWND 10095068, visible Default
desktop; foreground not claimed) redirected both final-color writers to an
external-declared frame-relative rgba8_srgb transient. Frame 1302 reported
successful PT and tone mapping into that logical resource, hash
`5c8a6a82054b8e96`. The final-color capture exported and was visually inspected:
Sponza beauty was rendered from the transient export. No VUID/validation error
was found in logs mcp-engine-20261129T070640.240278Z.*.log. Screenshot:
save/screenshots/validation/rg3-production-transient-presentation.png; graph
record: build/rg3-production-transient-export-evidence.json. The source was
restored and the engine stopped. The final built engine SHA-256 is
`e7728a2d625ccb9869a286aa9fce9901ada2c7641357468478f678189872b054`;
the earlier unchanged-executable source-edit proof retains its own SHA above.

Latest builds: rg3-production-offline-contract-build.log,
rg3-production-export-consumer-build.log and
rg3-production-export-fixture-build.log. Latest preview/results:
rg3-production-export-final-{preview,results}.log. The last scoped placement
check also includes RenderSystem's view consumer, CLI and the test backend;
structural checks passed. Native algorithms, GPU ownership, submission and
retirement remain unchanged. Additional sub-resolution/native extent contracts,
precise edge witnesses and shader ABI preflight remain follow-up scope; current
production fixtures use the existing frame layouts.


### Production continuation file manifest

- [.gitignore](../../.gitignore)
- [.spec/journal/2026-11-29-render-graph-rg3.md](../../.spec/journal/2026-11-29-render-graph-rg3.md)
- [.spec/specs/render-graph-rg3.md](../../.spec/specs/render-graph-rg3.md)
- [asset/pipeline/production.renderpipeline](../../asset/pipeline/production.renderpipeline)
- [docs/asset/asset_module.md](../../docs/asset/asset_module.md)
- [docs/render/TODO.md](../../docs/render/TODO.md)
- [docs/render/render_graph/.plan/RG3.md](../../docs/render/render_graph/.plan/RG3.md)
- [docs/render/render_graph/.review/RG3.md](../../docs/render/render_graph/.review/RG3.md)
- [docs/render/render_graph/PLANS.md](../../docs/render/render_graph/PLANS.md)
- [docs/render/render_graph/TODO.md](../../docs/render/render_graph/TODO.md)
- [docs/render/render_graph/overview.md](../../docs/render/render_graph/overview.md)
- [docs/status.md](../../docs/status.md)
- [engine/runtime/core/data/pipeline_declaration.cpp](../../engine/runtime/core/data/pipeline_declaration.cpp)
- [engine/runtime/core/data/pipeline_declaration.h](../../engine/runtime/core/data/pipeline_declaration.h)
- [engine/runtime/render/deferred_renderer.cpp](../../engine/runtime/render/deferred_renderer.cpp)
- [engine/runtime/render/deferred_renderer.h](../../engine/runtime/render/deferred_renderer.h)
- [engine/runtime/render/passes/temporal_aa_pass.cpp](../../engine/runtime/render/passes/temporal_aa_pass.cpp)
- [engine/runtime/render/passes/temporal_aa_pass.h](../../engine/runtime/render/passes/temporal_aa_pass.h)
- [engine/runtime/render/pipeline_validate_main.cpp](../../engine/runtime/render/pipeline_validate_main.cpp)
- [engine/runtime/render/prepared_render_asset_catalog.cpp](../../engine/runtime/render/prepared_render_asset_catalog.cpp)
- [engine/runtime/render/prepared_render_asset_catalog.h](../../engine/runtime/render/prepared_render_asset_catalog.h)
- [engine/runtime/render/render_graph/pipeline_compiler.cpp](../../engine/runtime/render/render_graph/pipeline_compiler.cpp)
- [engine/runtime/render/render_graph/pipeline_compiler.h](../../engine/runtime/render/render_graph/pipeline_compiler.h)
- [engine/runtime/render/render_graph/render_graph_executor.cpp](../../engine/runtime/render/render_graph/render_graph_executor.cpp)
- [engine/runtime/render/render_graph/render_graph_executor.h](../../engine/runtime/render/render_graph/render_graph_executor.h)
- [engine/runtime/render/render_pass_declaration.cpp](../../engine/runtime/render/render_pass_declaration.cpp)
- [engine/runtime/render/render_pass_declaration.h](../../engine/runtime/render/render_pass_declaration.h)
- [engine/runtime/render/render_system.cpp](../../engine/runtime/render/render_system.cpp)
- [engine/test/support/fake_render_backend.h](../../engine/test/support/fake_render_backend.h)
- [engine/test/support/production_pipeline_fixture.h](../../engine/test/support/production_pipeline_fixture.h)
- [engine/test/unit/render/CMakeLists.txt](../../engine/test/unit/render/CMakeLists.txt)
- [engine/test/unit/render/fixtures/production_legacy_access_hashes.json](../../engine/test/unit/render/fixtures/production_legacy_access_hashes.json)
- [engine/test/unit/render/pipeline_compiler_test.cpp](../../engine/test/unit/render/pipeline_compiler_test.cpp)
- [engine/test/unit/render/prepared_render_asset_catalog_test.cpp](../../engine/test/unit/render/prepared_render_asset_catalog_test.cpp)
- [engine/test/unit/render/render_graph_compatibility_test.cpp](../../engine/test/unit/render/render_graph_compatibility_test.cpp)
- [engine/test/unit/render/render_system_test.cpp](../../engine/test/unit/render/render_system_test.cpp)
- [engine/test/unit/runtime/render_asset_preparer_test.cpp](../../engine/test/unit/runtime/render_asset_preparer_test.cpp)
- [resouce/pipeline/tone_map_fixture.renderpipeline](../../resouce/pipeline/tone_map_fixture.renderpipeline)
