# RG3.6 execution — 2026-11-29

Baseline 3cedc7c. Preserve seven existing MCP lifecycle working files. No commit
requested. Scope/acceptance: [spec](../specs/render-graph-rg3.6.md).

## Ownership and reference gate

Inspected Asset RefreshPipelineSource/SourceCapture and AssetManager std::async,
Resource PreparePipelineBundle, Render Composer/Lowering/native catalog,
KimPeanutPipeline, AsyncQueue and native command/MCP generation. Extend Asset for
source/cache/discovery storage, Render for semantic metadata/overrides, and add a
focused Runtime pipeline-authoring coordinator shared by CLI and commands. Do not
put filesystem access in Render or a second compiler in Python. Existing async
infrastructure is AsyncQueue plus std::async, not a general worker pool; bounded
CPU validation will reuse those patterns with explicit admission limits.

Placement: build/rg36-placement-before.log passed structural checks.

Re-read Falcor RenderGraph.h at 759aad033ff610fb0d82c74f7e0a508d0096d5f2,
blob 10a204e529cbd815733a1a14bbfd4af33c45dc48 via GitHub. It exposes graph-scoped
compilation/update and mRecompile, not immutable validation certificates or safe
GPU candidate rollback. Reuse its scoped recompile principle; exact-input reuse
and transactional gating are KimPeanut-specific design decisions. No source copied.

RG4 remains the required owner of live GPU trial/publication/restoration. CPU
workflow results will explicitly report this gate rather than mutate an active
renderer to make the warm-loop counter appear to pass.

## Implementation and ownership

Asset extends the existing source capture with exact-byte parse reuse, immutable
source overlays, stable closure rechecks, bounded discovery and generated JSON
storage. Resource's existing PreparePipelineBundle remains the artifact owner.
Render extends its existing composer with qualified instance parameter overlays,
static native impact/ABI metadata and conservative impact classification.

RuntimePipelineWorkflow is a focused coordinator consumed by KimPeanutPipeline
and the Render command provider. It owns contexts, bounded CPU tickets/workers and
exact-signature full-result caching. It reuses AsyncQueue/std::async and the
existing compiler/inspection serializers. RenderGraph's existing atomic graph
identity supports concurrent compilation. Workers retain immutable CPU inputs
and a metadata-only catalog; no live renderer pointers/factories/GPU handles.
Local request/recipe helpers stay with this coordinator because their state and
lifetime belong to its contexts. No new Graphics/backend dependency or GPU
lifetime authority was introduced. Runtime/Editor dependencies remain acyclic.

The first command location failed the generator's domain-owner rule. Move the
declarations and provider to Render/command, inject the Runtime execution
callback at composition, and retain registration tokens in RuntimeContext.
Do not weaken the generator's ownership check. Ten native commands now expose
the same JSON contract as CLI and MCP; total generated definitions are 90.

Index freshness is explicit: describe/validate reuse known reverse edges rather
than rescan every root, and always capture/check the selected current closure.
Other roots are listed consumers, not silently validated certificates. Native
catalogs separate factory availability from static ABI. CLI identity hashes the
executable; embedded Runtime currently labels its weaker contract-build stamp.

Candidates persist base/source bytes, overlays, revision identities and reports
under save/render_pipeline. Pending CPU checks cannot publish. Tickets coalesce,
supersede/discard explicitly and retain historical/interrupted/stale status.
Source/full cache limits and cold comparison are documented in agent_workflow.
Cold comparison assembles all inspection pages; routine ticket output is compact.
Failed compiler phases and persistence failures do not masquerade as passed work.

Four focused recipe definitions check CPU root/mode/extent/feature/scope and
enabled/live native subjects. They report asset/device/GPU checks as unverified.
The recipe integration test caught a generic tone-map guard name; corrected it
to the actual production render.raster_tone_map contract. GPU requests report
blocked_rg4_transaction with no fabricated capture or history/restoration claim.

## Files changed by this task

- Asset: engine/runtime/asset/CMakeLists.txt, pipeline_loader.h/.cpp,
  pipeline_workspace.h/.cpp; neutral data: engine/runtime/core/data/pipeline_declaration.h.
- Runtime: engine/runtime/CMakeLists.txt, runtime_global_context.h/.cpp;
  engine/runtime/pipeline_workflow/CMakeLists.txt, pipeline_workflow.h/.cpp,
  pipeline_index.h/.cpp, pipeline_validation.h/.cpp.
- Render: engine/runtime/render/CMakeLists.txt, pipeline_validate_main.cpp,
  render_pass_declaration.cpp; render_graph/pipeline_compiler.h/.cpp,
  pipeline_composition.cpp, pipeline_impact.h/.cpp; command/CMakeLists.txt and
  pipeline_workflow_commands.h/.cpp/.commands.h.
- Tests: engine/test/unit/render/CMakeLists.txt and pipeline_workflow_test.cpp;
  mcp/test_pipeline_workflow.py.
- MCP: mcp/pipeline_workflow.py, server.py, command/index.json, command/render.json,
  command_catalog.json, README.md and AGENTS.md. Shared existing lifecycle hunks
  are preserved; engine_bridge.py and test_engine_bridge.py were not edited here.
- Docs: docs/render/render_graph/agent_workflow.md, .plan/RG3.6.md,
  .review/RG3.6.md, PLANS.md, TODO.md, declarations.md, overview.md;
  docs/status.md; this journal and .spec/specs/render-graph-rg3.6.md.

## Validation — Level 3, scoped

Builds, previews and logs are generated under build/ and are not commit inputs.

```powershell
cmake --build build --config Debug --target PipelineWorkflowTest KimPeanutPipeline KimPeanutEngine RenderPipelineTest -- /m:1
ctest --test-dir build -C Debug -N -R '^(PipelineWorkflowTest|PipelineSourceTest|PipelineAssetTest|PipelineCompilerTest|PipelineBundleTest)\.'
ctest --test-dir build -C Debug -R '^(PipelineWorkflowTest|PipelineSourceTest|PipelineAssetTest|PipelineCompilerTest|PipelineBundleTest)\.' --output-on-failure
.venv/Scripts/python.exe -m unittest discover -s mcp -p test_pipeline_workflow.py -v
.venv/Scripts/python.exe -m unittest discover -s mcp -p test_command_catalog.py -v
.venv/Scripts/python.exe -m unittest discover -s tools/command -p test_generate_catalog.py -v
python tools/command/generate_catalog.py --check --audit
```

Results:

- Initial compile exposed the new command provider's missing private JSON include
  dependency; corrected its target link. No environment compilation blocker.
  Selected Debug targets and final incremental builds passed.
- Preview selected exactly 28 affected C++ cases; all passed. After final
  reporting/recipe hardening, previewed and reran the 11 workflow cases; all
  passed. The last native recipe-name correction is covered by the CLI consumer
  test. Existing source/compiler/bundle consumer results remain valid.
- Six Python workflow tests passed: real native helper, twenty edits in one PID,
  independent contexts/discard, all four Vulkan CPU recipes plus OpenGL SSAO,
  cold equivalence, unsupported OpenGL PT, warm transport, malformed responses,
  bounded timeout, input limits and process cleanup. Five catalog tests and nine
  generator tests passed (20 Python cases total). SDK server import and all five
  typed helper registrations succeeded; py_compile passed.
- Generator check/audit passed: 90 definitions, zero unresolved native sites;
  definition hash 377bddb66c7396d1c69762ec711b33a0aba886a91ae4eedbc00fc113b51f6083.
- Placement before/final checks passed (build/rg36-placement-before.log and
  build/rg36-placement-final.log). Semantic review confirms Asset filesystem,
  Resource preparation, Render semantics and Runtime coordination ownership.

Live correctness run used MCP launch/connect/commands/poll/capture/stop, with no
raw socket fallback. Rebuilt Debug Vulkan, normal validation-enabled build,
CLI-selected pipeline/raster.renderpipeline, level/r7_raster_fixture.level and
its startup camera. GLFW30 process 32200 was visible on Default; actual foreground
handle matched. No source/setting edits or performance sampling occurred.

The readiness helper first reported a first-frame query failure after startup
ready. Explicit stats request 2 subsequently completed: frame 1092, viewport
1201×661, PT inactive, ray-query shadows active (actual hybrid mode). Record this
transient readiness result rather than claiming the helper itself passed.
Native describe/validate/status/test/discard succeeded: isolated TAA scale 0.4,
CPU graph_valid, cold/full equal, GPU readiness false, GPU trial blocked on RG4.
Accepted snapshots advanced frames 1314→1717 while generation 3 and definition
718f7eaa7a08dd8c stayed unchanged; the TAA origin remained the authored default.
Capture request 3 exported save/screenshots/validation/rg36-vulkan-accepted-20261129.png;
visually inspected the lit fixture geometry/materials. Observation succeeded with
empty diagnostic; no VUID/validation-error text appeared in the captured logs.
Stopped the owned engine. This run precedes the final CPU-only rejected-phase
and recipe-subject guard refinements; final unit/CLI checks cover those paths.

Full repository CTest and the 1,024-condition migration oracle were not repeated:
this adds a CPU authoring path and leaves production default access declarations
unchanged. No rebuilt RelWithDebInfo timing run was made; Debug timings are
diagnostic only. Twenty CPU edits are correctness/no-restart evidence, not GPU
warm-loop or performance acceptance.

## Remaining acceptance

RG3.6's independent CPU workflow is verified; the entire stage remains open for
RG4-dependent GPU trial/publication/restoration, live device/provider/extent
epochs, history/AS isolation, fixture preflight, candidate-tagged capture and
measurement, twenty warm GPU edits and matched latency evidence. Current CPU
recipe results cannot certify actual GPU mode or assets. Native recording-only
structure rebinding remains conservative/full; persisted reports are historical,
not trusted cross-process compiled caches. New typed MCP tools require the MCP
server to reload; existing execute_engine_command already exercises native routes.

No commit requested or created. Preserve the seven pre-existing lifecycle files
and unrelated changes when preparing any later commit.
