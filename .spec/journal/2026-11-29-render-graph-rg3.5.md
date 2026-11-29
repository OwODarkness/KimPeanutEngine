# RG3.5 implementation — 2026-11-29

## Boundary and acceptance

Implement explicit renderer pipeline selection, schema-v2 typed component
composition, immutable source closures and source provenance, then extract the
production raster/PT features. RG3.6 indexing and RG4 live publication remain
separate. Acceptance follows [RG3.5](../../docs/render/render_graph/.plan/RG3.5.md).

## Ownership gate

Operation: prepare a selected, revision-pinned source closure and lower public
component connections into the existing graph, preserving native semantics.
Inspected Data ParsePipelineDocument, Asset LoadPipelineAsset/AssetManager,
Resource PreparePipelineArtifact, Runtime RenderAssetPreparer, prepared catalog,
Render Lowering/DeferredRenderer/RenderSystem, and profile compatibility projection.
Extend those owners: Data carries bounded syntax, Asset resolves/refreshes sources,
Resource normalizes immutable bundles, Render composes and validates native
semantics. Composition is a focused Render helper, not a second scheduler. Runtime
passes explicit prepared identity; shader built-ins retain their existing owner.
Native GPU/history/AS ownership and submission lifetime remain unchanged.

Read-only placement evidence: `build/rg35-placement-before.log`. Initial working
tree contains prior authoring documentation and unrelated MCP lifecycle changes;
preserve both. No commit requested.

## Validation plan

Target parser/bundle/compiler/selection and direct Render consumers; preview CTest
selection. Compare modular and frozen v1 graph dependencies, resources, exports,
lifetimes and native accesses. Validate Debug Vulkan/OpenGL rendering and history
failure/recovery through MCP. Reuse unchanged evidence; no performance claim or
full repository suite by default. Pending checks are not passing evidence.


## Implementation progress

- Added bounded v2 root/fragment syntax, typed public interfaces, explicit scalar
  forwarding, local namespaces and root feature facts, retaining v1 decoding.
- Asset captures typed fragment dependencies and stable immutable source closures.
  Refresh creates a separate bundle; cached child source mismatches reject during
  Runtime preparation instead of publishing mixed revisions. Resource supplies
  the closure hash and known source revisions; shader revision availability stays
  explicit.
- Render composition lowers aliases and forwarded parameters into existing
  lowering. It retains source and binding origins, whole-context capacity checks,
  and shared-storage lineage. Composition is cached before lazy variant checks.
- Runtime scene3d owns its default and CLI override. The universal FramePipeline
  built-in is removed. Catalog handoff and renderer context are explicit.
- Extracted the production features/raster/PT/AS declarations and removed the
  monolith. The committed v1 source is retained only as a versioned test oracle.
- First CPU slice: 13 selected Asset/Bundle/Compiler tests passed. Initial modular
  checks passed dependency/export/lifetime parity and pinned TAA parameter edits.
  A negative lineage case exposed dormant-branch lineage validation deferred to
  execution; moved it into static validation. A measurement test incorrectly
  assumed optional custom metric descriptors represented baseline CPU/GPU/work
  slots; corrected it to assert those automatically serialized observations.

Build/check results remain pending until the final coherent incremental build and
collected tests. Builds are serialized; no performance sampling is underway.


Shared-window hosts also use the existing scene promotion transaction (including
Audio/Terrain presentation). Engine application composition therefore selects the
packaged default before host initialization; scene3d may override it through its
CLI request. This preserves those consumers without restoring a mandatory Render
built-in or teaching Render about file paths. Their presentation algorithms are
unchanged; targeted startup consumers and the regular audio GUI need verification.


## CPU and runtime evidence collected

- Debug targets: KimPeanutPipeline, RenderPipelineTest, RenderGraphTest,
  RenderSystemTest, RenderAssetPreparerTest, RenderPassScheduleTest,
  RuntimeLaunchOptionsTest, RuntimeStartupTest and KimPeanutEngine built serially.
  Logs: `build/rg35-build-final.log`, `build/rg35-provenance-build.log` and later
  focused projection/readiness build logs. Initial compile failures were missing
  a test include; corrected before collected evidence.
- CTest previews: `build/rg35-affected-preview.log` (93 cases),
  `build/rg35-final-consumers-preview.log` (42). The full 1,024-condition access
  oracle passed in 76.03 seconds. Four modular tests passed dependency/export/
  lifetime coverage, immutable local edits, source witnesses and repeated native
  instances. The initial 93-case run had one ordering-characterization failure:
  independent GBuffer now precedes shadow roots. Its expected declaration order
  was updated; 42 final affected consumer cases passed. No required graph edge was
  removed to preserve an arbitrary tie order. Parser/Asset/Resource/selection and
  startup cases passed; previews/results are under `build/rg35-*.log`.
- CPU CLI: default raster/hybrid/PT plus selected raster/PT roots all returned
  valid JSON. Default closure has 12 documents; the raster root has 11. Reports
  include source manifests and qualified source/binding provenance.
- Vulkan Sponza baseline: PID 26808, GLFW30 HWND 2426390, visible Default desktop;
  foreground equality was observed. Debug uses standard Vulkan validation
  (`vulkan_device.cpp`, NDEBUG-controlled). Graph frame 1232 succeeded in
  hybrid_ray_query mode, 17 catalog instances, source revision a702c0ea1597c34b.
  Scene camera was the fixture default; captures are 1201x661. Beauty, world
  normals and fog transmittance were visually inspected. No VUID/validation error
  was found in the task's stdout/stderr logs.
- Source-only trial: edited only SSAO and TAA feature files. Added private AO
  storage and agent_ssao_probe, connected filter.raw to it, and set the public TAA
  default to 0.5. The running accepted graph retained revision a702c0ea1597c34b
  and 17 slots. The new process (PID 13096, GLFW30 HWND 7407422, visible Default)
  read revision ae8cf6174f48a454 with 18 slots. At frame 1563 the qualified probe
  executed one draw and had CPU/GPU measurements, leaf /passes/2 and full chain.
  TAA's configuration hash changed; CPU tests verify the resolved 0.5 scalar.
  Only owner files changed; all 14 packaged source files were restored byte-for-
  byte afterwards. The executable SHA256 remained
  cfa2c08bf38e967eb88597cdf6a9487eb51c4a512230d349862dded03095867a
  throughout this trial. No C++ build occurred between its launches.
- PT in that Vulkan process: mode path_tracing, PT active, 262 samples and one
  dispatch observed; the beauty capture was visually inspected. Injected rejection
  recorded failure frame 2218; later graph frame 2433 succeeded and samples
  advanced to 541. Dynamic graph evidence remained correct. This exposed a stale
  short-name lookup in legacy outcome projection; fixed below before acceptance.
- OpenGL selected raster root: PID 21632, GLFW30 HWND 2557462, visible Default
  desktop (foreground was not obtained, so no focus claim). Graph frame 3057
  succeeded, mode deferred, 15 instances and complete GPU coverage. Source is
  raster.renderpipeline, selection provenance CLI --render-pipeline, revision
  3b91c3cb21464f4b. Beauty, world normal and fog captures were inspected. RT was
  disabled explicitly for this consumer. This is correctness evidence, not a
  cross-API performance comparison.

### Final corrections under verification

Legacy outcome projection now resolves qualified leaf aliases and rejects
ambiguous aliases, and RenderSystem copies the same-frame failure snapshot after
finalization. A regression asserts the qualified tone-map skipped-dependency
outcome, its failure snapshot and subsequent recovery. All 29 affected renderer/
TAA consumers passed after that correction.

An explicit PT root initially tried PT during the empty loading frame and failed
startup. Root requests must not overwrite scene readiness facts. The native scene
preparation now reads the selected mode request; compilation intersects root
requests with resolved Runtime facts. The existing JSON raster fallback handles
loading/unavailable scenes. A new selected-root readiness test and a fresh GPU
run are pending. This introduces no C++ fallback topology.

All milliseconds in runtime evidence are Debug diagnostic samples. No performance
acceptance, broad fixture acceptance, complete CTest or hot publication is claimed.
The native GPU/history owners, API dependencies and thread ownership are unchanged.


## Final acceptance and remaining boundaries

- Final readiness build: `build/rg35-readiness-final-build.log`, success. Final
  executable SHA256:
  1deefbbbbff9a6bbd81e564428345501ad0b67a173128ea73d280f24fcdb6f5c.
  The source-only trial used the earlier recorded executable; subsequent changes
  were confined to readiness gating and compatibility failure projection. Source
  composition/forwarding evidence was reused for unchanged behavior.
- Final 34-case CTest selection (five modular, 29 renderer/TAA consumers) passed:
  `build/rg35-ready-final-preview.log`, `build/rg35-ready-final-results.log`.
  Combined scoped evidence covers 98 distinct affected test cases, including the
  previously collected 1,024-condition access oracle. Full CTest was not run.
- Final explicit PT root: PID 10888, GLFW30 HWND 3475958, visible Default desktop,
  foreground equality verified. R7 fixture/camera, 1201x661 capture, Debug Vulkan
  default validation settings. Even with Runtime's --disable-path-tracing request,
  the selected PT root requests native PT preparation. Loading uses its authored
  fallback; graph frame 3038 successfully executed PT with a GPU sample and ray
  dispatch. Source f6ef2ec30e9ba095 identifies path_tracing.renderpipeline with CLI
  provenance. Stats frame 3169 reported requested=false, effective=true, 3185
  samples. Beauty was visually inspected.
- Final injected rejection: frame 3420. Later stats frame 4522 showed 4537 samples,
  PT active, legacy PT outcome failed and dependent tone map skipped_dependency.
  Dynamic graph frame 5640 succeeded. This verifies the corrected qualified-name
  projection and recovery. No VUID/validation error was found in its stdout/stderr.
  Graph/selected-stat evidence is under `build/rg35-runtime-final-evidence.json`.
- Audio basic consumer check: PID 6924, GLFW30 HWND 5505064, visible Default desktop,
  foreground equality verified. audio.status succeeded with Ready/import prompt,
  empty error and no pending imports. Its existing standalone startup phase still
  reported instantiating_level and capture.glfw_window was unregistered; no complete
  Audio visual/playback acceptance is claimed. This is outside RG3.5 and matches
  the separate standalone lifecycle/capture boundary. All task-owned engine
  processes were stopped after checks.
- Final placement evidence `build/rg35-placement-final.log` passed structural
  checks. Semantic review confirmed Data/Asset/Resource/Render direction, source
  loading ownership, immutable bundles and retained native GPU/history/AS owners.
  No new GPU owner, native dependency or background worker was added. Composition
  is the focused Render owner of interface expansion; graph scheduling reuses the
  existing compiler. Legacy projection remains separate from graph registration.
- Markdown path/JSON-example checks and git diff --check passed. Shipped assets
  are explicitly whitelisted; experiment sources below their folders remain
  ignored. No binaries/logs/captures are tracked and no commit was requested.

RG3.6 indexing/impact/cache jobs and warm recipes, RG4 live publication/rollback,
sub-resolution contracts and wider shader ABI/fixture/performance gates remain
open. Source refresh here supplies a new CPU candidate without mutating an active
Asset or renderer; it does not implement live activation. The implementation uses
existing full-frame production layouts. Independent native owners remain scoped
by renderer context, not by source-file namespace.

## Changed-file manifest

The following includes this stage's code/assets/docs and the prior authoring plan
it extends. Pre-existing MCP lifecycle edits are preserved; only the RG3.5 usage
section in mcp/README.md was added by this stage. Captures/logs/scripts remain
ignored under save/build.

- `.gitignore`
- `.spec/journal/2026-11-29-render-graph-authoring-plan.md`
- `.spec/journal/2026-11-29-render-graph-rg3.5.md`
- `.spec/specs/render-graph-rg3.md`
- `asset/pipeline/features/diagnostics/diagnostics.renderpipeline`
- `asset/pipeline/features/gbuffer/gbuffer.renderpipeline`
- `asset/pipeline/features/height_fog/height_fog.renderpipeline`
- `asset/pipeline/features/lighting/lighting.renderpipeline`
- `asset/pipeline/features/shadows/shadows.renderpipeline`
- `asset/pipeline/features/ssao/ssao.renderpipeline`
- `asset/pipeline/features/temporal_aa/temporal_aa.renderpipeline`
- `asset/pipeline/features/tone_map/tone_map.renderpipeline`
- `asset/pipeline/path_tracing.renderpipeline`
- `asset/pipeline/path_tracing/path_tracing.renderpipeline`
- `asset/pipeline/path_tracing/scene.renderpipeline`
- `asset/pipeline/production.renderpipeline`
- `asset/pipeline/raster.renderpipeline`
- `asset/pipeline/raster/deferred.renderpipeline`
- `asset/pipeline/scene3d.renderpipeline`
- `docs/asset/asset_module.md`
- `docs/render/TODO.md`
- `docs/render/render_graph/.plan/RG3.5.md`
- `docs/render/render_graph/.plan/RG3.6.md`
- `docs/render/render_graph/.plan/RG3.md`
- `docs/render/render_graph/.plan/RG4.md`
- `docs/render/render_graph/.review/RG3.5.md`
- `docs/render/render_graph/PLANS.md`
- `docs/render/render_graph/TODO.md`
- `docs/render/render_graph/declarations.md`
- `docs/render/render_graph/overview.md`
- `docs/render/render_graph/references.md`
- `docs/status.md`
- `engine/runtime/application/scene_3d_host.cpp`
- `engine/runtime/application/scene_3d_host.h`
- `engine/runtime/application/scene_3d_registration.cpp`
- `engine/runtime/asset/pipeline.h`
- `engine/runtime/asset/pipeline_loader.cpp`
- `engine/runtime/asset/pipeline_loader.h`
- `engine/runtime/core/data/pipeline_declaration.cpp`
- `engine/runtime/core/data/pipeline_declaration.h`
- `engine/runtime/core/resource/pipeline_processor.cpp`
- `engine/runtime/core/resource/pipeline_processor.h`
- `engine/runtime/engine.cpp`
- `engine/runtime/launch_options.cpp`
- `engine/runtime/launch_options.h`
- `engine/runtime/render/CMakeLists.txt`
- `engine/runtime/render/deferred_renderer.cpp`
- `engine/runtime/render/deferred_renderer.h`
- `engine/runtime/render/pipeline_validate_main.cpp`
- `engine/runtime/render/prepared_render_asset_catalog.cpp`
- `engine/runtime/render/prepared_render_asset_catalog.h`
- `engine/runtime/render/render_graph/pipeline_compiler.cpp`
- `engine/runtime/render/render_graph/pipeline_compiler.h`
- `engine/runtime/render/render_graph/pipeline_composition.cpp`
- `engine/runtime/render/render_graph/pipeline_composition.h`
- `engine/runtime/render/render_graph/render_graph_inspection.cpp`
- `engine/runtime/render/render_graph/render_graph_observation.cpp`
- `engine/runtime/render/render_graph/render_graph_observation.h`
- `engine/runtime/render/render_graph/render_graph_observation_types.h`
- `engine/runtime/render/render_profile.cpp`
- `engine/runtime/render/render_system.cpp`
- `engine/runtime/render/render_system.h`
- `engine/runtime/render_asset_preparer.cpp`
- `engine/runtime/render_asset_preparer.h`
- `engine/runtime/runtime_global_context.cpp`
- `engine/runtime/runtime_global_context.h`
- `engine/test/support/production_pipeline_fixture.h`
- `engine/test/unit/render/fixtures/production_v1.renderpipeline`
- `engine/test/unit/render/pipeline_compiler_test.cpp`
- `engine/test/unit/render/render_graph_compatibility_test.cpp`
- `engine/test/unit/render/render_system_test.cpp`
- `engine/test/unit/runtime/launch_options_test.cpp`
- `engine/test/unit/runtime/render_asset_preparer_test.cpp`
- `mcp/README.md`
