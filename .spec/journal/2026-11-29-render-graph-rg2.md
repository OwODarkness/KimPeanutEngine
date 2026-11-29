# 2026-11-29 — RG2 graph-native measurement and inspection

## Baseline and placement

HEAD: 1ae1571. Pending MCP/startup journal, bridge, server, docs/catalog and two
readiness tests remain unrelated working changes and must be preserved.
The user authorized [RG2](../../docs/render/render_graph/.plan/RG2.md); the
[execution contract](../specs/render-graph-rg2.md) defines the implementation boundary.

Operation: make baseline observation derive from graph instances rather than
RenderProfilePass, manual CPU/draw accounting, fixed inspector lists or startup
GPU registration. Inspected compiler/frame/executor/bindings, native pass
declarations, DeferredRenderer/RenderSystem/ProfileWindow, Vulkan/OpenGL query
owners, common recorder counters, the neutral inspector and Runtime stats provider.

Reuse decisions: compiler owns catalog/provenance; executor owns generic scopes;
Graphics keeps query pools, emitted work and completion identity; a focused Render
collector owns bounded joins/publication. Existing domain command adapters and
Engine's copied statistics seam provide inspection. No generic utility owner or
shared mutable context is introduced. Query/token state belongs to its domain
provider and catalogs are immutable/shared.

Current defects confirmed: fixed enum-to-ID mapping, profile-sized arrays,
manual per-pass draw/CPU attribution, repeated UI/export totals, startup-frozen
64-ID query registration, GPU samples lacking originating frame/serial, and
OpenGL GL_QUERY_RESULT reads without availability checks.

## Reference source

Re-read Sakura at pinned commit c0fdb2bb30074058cb98df98b8134559d13d67b0:
`engine/modules/render/render_graph/include/SkrRenderGraph/frontend/render_graph.hpp`
and `backend/graph_backend.hpp`. The frontend's RenderGraphProfiler receives
acquire/command/pass/commit callbacks with graph, executor and PassNode; backend
execution accepts that profiler and exposes frame wait/check. Adopt instance-based
observation and submission boundaries. Keep this engine's common recorder and
cached compile model; do not copy CGPU encoders, synchronous waits or every-frame
analysis. Public source was read through GitHub MCP; no source was imported.

## Baseline preparation

RelWithDebInfo KimPeanutEngine built successfully before native edits, with the
existing LNK4098 mixed-CRT warning. A visible Vulkan Sponza baseline was launched
through MCP with --disable-ray-tracing for a matched deferred workload. Performance
sampling is separate from builds/tests. This is not RG1/R5 closure evidence.

The external 100-distinct-frame sampler was interrupted by window minimization
and is not accepted as a completed sample. The engine's own initial window was
already complete (120 warm-up frames, 300 samples); its published CPU summary and
matched configuration are retained in build/rg2-baseline-sample.json. Minimized
GLFW30 was verified on the Default desktop. No foreground claim or forced restore
was made. The baseline engine was stopped before native builds/tests resumed.

## Implementation and scoped validation

Added compiler-owned catalogs and typed metric metadata; generic executor CPU
phase/native-counter scopes; dynamic backend frame mappings with actual submission
identity; a bounded Render collector; graph-derived summaries/statistics/neutral
inspector; and six domain-owned immediate read-only inspection commands. Native
query storage supports 256 scopes. Vulkan retains maps at the existing fenced
frame slot and honors timestamp valid bits; OpenGL uses four availability-polled
slots. Metadata/catalog preparation stays out of the per-frame validation path.

Removed renderer enum-to-timestamp translation, manual pass CPU/draw attribution,
fixed inspector row iteration and fixed backend startup registration. Kept the
old flat-stat structures as a derived compatibility projection only. The inspector
now serializes export JSON on demand instead of rebuilding it every UI frame.
Target footprints include depth; shared physical groups are counted once.
Unsupported buffer/AS allocation history, external recorder-bypassing work counts,
queue span and future source/shader provenance are not fabricated.

All affected Debug targets built. The first profile-window test fixture introduced
an unintended compiler linkage into its isolated test target; replaced it with a
pure observation fixture rather than broadening that target's dependencies.
Previewed the explicit affected CTest set: 166 cases (31 Graphics, 128 Render,
7 Runtime). All 166 passed in 60.88 seconds. Catalog generation/check/source-shape
audit passed with 80 definitions, zero unresolved sites, hash
4efeca62c50a829d8c47d5fc538e0e9a5794953f4298c57f568c45c9e3772dca.
Nine generator and five offline catalog tests passed. The unrelated startup
Python files and readiness tests were preserved, not rewritten for RG2.

Debug Vulkan Sponza launched through the owning MCP server. PID 31604's GLFW30
window was verified visible on the Default desktop; foreground equality was true
at the first check and false at a later check. Native catalog identity matched.
An initial CPU-complete/GPU-pending snapshot and a later complete frame were
observed; reused directional shadows retained identity/outcome and null GPU time.
Further runtime/capture/performance acceptance is pending below.

Semantic review found the temporary flat-stat projection still depended on native
user_key ordinals. Moved the existing Runtime stats name mapping to RenderProfile's
legacy owner and project by stable instance name; adding/reordering dispatch IDs
cannot relabel historical fields. Inspected RenderProfile, Runtime stats and
DeferredRenderer/RenderSystem; placement passed before the change. This is a
compatibility adapter, not a second graph measurement registry. A test-only alias
wrapper attempted private Adopt; removed that fixture rather than broadening GPU
ownership access. Version-sharing coverage remains in the resource observation test.

## Runtime and environment evidence

The fresh SDK helper initially stalled before spawning its MCP server. A bounded
faulthandler probe isolated the first environment error: Windows asyncio's
`socket._fallback_socketpair` blocked in accept while creating the Proactor
self-pipe inside the sandbox. No engine/graph failure was inferred from that.
Stopped only the identified task helpers and reran the MCP SDK client outside
the sandbox. All runtime operations remained MCP tools; no raw engine IPC or
Editor-console scraping was used.

Debug Vulkan runtime: raster frame 7666 / submission 7667 had complete GPU
coverage; capture frame 7673 automatically included CaptureView. PT dispatch,
Fog's false-condition explanation, injected required PT failure (frame 7686),
dependent RT tone-map skip and successful recovery (7687) passed. Pinned pass
queries retained their originating frame after a newer snapshot. Resource and
semantic diff queries succeeded. Debug GPU timings are diagnostic only.

Debug OpenGL runtime: PID 24848's GLFW30 window was visible on Default; foreground
equality was false. Raster frame 2310 / submission 2311 had complete GPU coverage;
capture frame 2320 automatically included CaptureView. No blocking query read was
introduced. Native stdout/stderr scans found zero Vulkan VUID/validation errors
and zero OpenGL invalid-operation/out-of-memory errors in these runs.

Both APIs used canonical textured level/sponza.level at 1201x661 with 469882996
resident asset texture bytes. Inspected rg2-{vulkan,opengl}-{base-color,scene-color}.png
under save/screenshots/validation and compared visually with the prior command-
naming Sponza captures. Geometry, textured fabric/stone and lighting remain
consistent; this is visual regression evidence, not pixel-identity or performance
acceptance. Captures/logs/SDK helpers stay ignored under save/ and build/.

Final semantic corrections add explicit recording/submission/presentation failure
stages, avoid counting unavailable GPU frames as samples, preserve valid delayed
GPU results when a current query ring is busy, deduplicate target storage by
opaque handle identity rather than wrapper address, and include declared but
unreported custom metrics in the UI. External work deltas are now exposed with
explicit common_recorder_only coverage; direct native calls are not claimed as
counted. Further focused tests and current-binary runtime acceptance follow.

The current-binary capture check exposed a sampling race: a one-frame CaptureView
observation was collected and its PNG completed, but the latest published frame
advanced before the client queried it. A 15-second polling attempt missed that
one-frame record. This is not accepted as durable event inspection. Extend the
existing collector with a bounded instance/outcome archive and explicit snapshot
selection, without any pass-specific retention list. Reused compiler/catalog,
collector and token-store owners; rejected capture-only state and hidden global
registries. Archive entries contain immutable CPU observation values/catalogs,
not native objects; keep archive bases free of archive pointers to prevent cycles.
Placement passed before this extension. Existing token consistency/expiry stays.

## Final implementation and validation

Completed the collector's automatic latest-instance/outcome archive: capacity
256 pairs, eight pending GPU frames and eight pinned inspection snapshots.
Archive entries retain original immutable frame/catalog pairs without GPU objects
or archive cycles. The one-frame CaptureView query now succeeds after capture has
become inactive. Added expiry, bounded eviction and weak-pointer release tests.
Legacy compatibility remains a derived stable-name projection. Custom metric
rows enumerate declared descriptors, including unavailable values.

Validation level: Level 4 affected dependency/consumer closure, with Level 3
Vulkan/OpenGL runtime checks and separate matched performance evidence. Commands executed:

```powershell
cmake --build build --config Debug --target RenderGraphTest RenderPassScheduleTest RenderSystemTest PerformanceStatsCommandProviderTest RenderCommandProviderTest KimPeanutEngine -- /m:1
cmake --build build --config RelWithDebInfo --target KimPeanutEngine -- /m:1
ctest --test-dir build -C Debug -N -R <explicit-affected-pattern>
ctest --test-dir build -C Debug -R <explicit-affected-pattern> --output-on-failure
python -m unittest discover -s tools/command -p test_generate_catalog.py
.venv\Scripts\python.exe -m unittest discover -s mcp -p test_command_catalog.py
```

Both builds passed; Release retains the existing LNK4098 mixed-CRT warning.
The initial 166 affected tests passed. After refinements, the previewed focused
39 tests passed; after archive completion, the final previewed 41 tests passed
in 9.21 seconds. These overlapping runs are not summed as unique coverage.
The final regex is preserved in build/rg2-final-ctest-pattern.txt; final results
are in build/rg2-archive-ctest-{preview,results}.log. Nine generator and five
offline-catalog tests passed after the archive extension. No complete repository
CTest suite was run. No builds/tests overlapped performance sampling.

Final catalog generation/check/audit passed: 80 native definitions, zero unresolved
sites, definition hash
80608ddc380b17e008a6e28f7ede735f2217da7eacdd9c3ebe5dcd0f4c2f4c08,
audit-input fingerprint
5e06746f36509a12975dabb54d80668643230d93a4557eb80674cff1376ae63f.
The earlier 4efeca catalog identity above is historical, not the final binary.
Evidence: build/rg2-final-catalog-audit.log.

Final placement ran tools/agent/placement.ps1 with all changed/untracked engine
paths and pattern RenderGraphObservationCollector|GraphInspectionStore|
PrepareGpuProfileFrame|RecordMetric. Structural checks passed in
build/rg2-placement-complete.log. Semantic review confirms reuse of compiler,
executor, collector, backend query and domain command owners. Native counters
stay in Graphics; archive/token state stays local to Render inspection. The
only new serialization dependency is private KP::NlohmannJson on Render; public
inspection contracts expose strings/neutral records, not JSON or backend types.
Engine composition injects published values and releases registration tokens
before module shutdown. No new worker/thread or GPU-resource lifetime is added.

## Final current-binary runtime evidence

Fresh MCP SDK sessions used canonical generated command schemas. All native
launches used the owning MCP tool outside the sandbox. Debug Vulkan PID 10088's
GLFW30 window and OpenGL PID 15944's GLFW30 window were verified visible on the
Default desktop; foreground equality was true at their initial checks. Foreground
state is a point-in-time observation. Final task engines were stopped after use.

| Check | Debug Vulkan | Debug OpenGL |
| --- | --- | --- |
| Complete raster CPU frame / submit serial | 1192 / 1193 | 1380 / 1381 |
| Retained one-frame capture | 1200, generation 354 | 1389 |
| Pinned pass/resource/explain/diff queries | Passed | Passed |
| Required PT failure and recovery | 1214 / 1216; recording stage and dependency skip verified | Not an OpenGL path |

Vulkan external UI work reported 48 draws/48 instances with explicit
common_recorder_only coverage. Raster archive reported 15 entries, zero evictions.
Current-binary runs again verified false-condition explanations, original pinned
identity and durable capture selection. Evidence is in
build/rg2-runtime-final-{vulkan,opengl}.{json,log}. Final stdout/stderr scans found
no VUID, Vulkan validation error/warning, GL_INVALID or GL_OUT_OF_MEMORY markers
in mcp-engine-20261129T042704.581361Z and
mcp-engine-20261129T043423.172346Z logs. Debug timings are diagnostic only.

Final API captures under save/screenshots/validation/rg2-final-* were inspected
for base color and scene color and compared to prior textured Sponza captures.
The visible profiler window rendered; the native semantic snapshot confirmed
Pass/Outcome/CPU/GPU/Draws columns (147 profiler subtree nodes). Lower pass rows
were clipped/offscreen. Computer-use scrolling failed twice because the helper
could not write its kernel assets (Windows error 3), so those lower rows were
not directly visually inspected. No console scraping was used. Generic row,
descriptor and data/schema behavior has unit coverage; this scene has no live
custom-metric producer. Profiler panel workspace state was restored exactly.

## Matched performance evidence

State: baseline 1ae1571 plus unrelated pending MCP startup changes; current state
adds uncommitted RG2 changes. Both executables were rebuilt RelWithDebInfo with
Vulkan, validation disabled by the existing NDEBUG build policy, canonical
level/sponza.level, deferred mode, --disable-ray-tracing, path tracing inactive,
actual RT disabled, viewport 1201x661, camera
[10.807430267333984, 1.5922199487686157, 0], and 469882996 resident texture bytes
with tracked residency complete. Scene/native draws were 294/342. Current runtime
catalog identity matched the final 80608ddc hash. No builds/tests ran while sampling.

| Completed engine window | CPU p50 ms | CPU p95 ms |
| --- | --- | --- |
| Baseline: 120 warm-up frames, 300 samples | 7.36265 | 9.734335 |
| RG2: 120 warm-up frames, 300 samples | 3.22070 | 7.874175 |

The baseline external poll was interrupted by minimization; only its completed
native 300-sample window is accepted. Exact native-window frame ranges were not
exported. A separate current external sample collected 100 distinct frames
4313–4941 over approximately 8.907 seconds:

| Current external sample | p50 ms | p95 ms |
| --- | --- | --- |
| Whole CPU frame | 5.59765 | 8.304405 |
| Graph execution | 1.29315 | 2.243995 |
| Command recording | 1.46450 | 2.640370 |
| Presentation | 0.55160 | 0.879005 |
| Executor metadata/counter observation timer | 0.02990 | 0.041025 |

The observation timer excludes collector/archive/query-export work; whole-frame
results include those consumers. These runs show no observed CPU regression in
this matched scenario. They do not isolate an RG2 speedup or prove general
performance across scenes; window/system variation and on-demand JSON export
also affect the comparison. Old GPU attribution was not a sound GPU baseline,
so no before/after GPU performance claim is made. Evidence:
build/rg2-{baseline,post-rg2}-sample.json and the current sampler log.

## Completion boundary and remaining work

Current-consumer RG2 acceptance is met: automatic discovery, generic CPU/GPU/work
and custom metrics, immutable consistent inspection, causal explanations and
short-lived outcome retention. Source changes are uncommitted. Final review
preserved unrelated MCP startup changes; only the README's RG2 instructions/count
and generated command shards are part of this task's MCP changes.

Buffer/AS allocation-provider history, pool reuse/high-water and retirement-event
timelines remain unavailable. Shader/asset revision provenance, external typed
parameters, validation-only source results and history-compatibility diffs await
RG3/RG4. No-build composition, draw scheduling, light clusters and executable
optimization strategies remain later stages. Historical R5/Cornell/native
transient-buffer gates are not closed by this task. Full collector/export cost
is not separately instrumented; lower profiler rows have the visual limitation
recorded above. No fabricated values fill these gaps.

## Changed-file manifest

### Native implementation and affected tests

- [engine/runtime/engine.cpp](../../engine/runtime/engine.cpp)
- [engine/runtime/engine.h](../../engine/runtime/engine.h)
- [engine/runtime/graphics/backend/common/command_recorder.h](../../engine/runtime/graphics/backend/common/command_recorder.h)
- [engine/runtime/graphics/backend/common/profile_counters.h](../../engine/runtime/graphics/backend/common/profile_counters.h)
- [engine/runtime/graphics/backend/common/render_backend.h](../../engine/runtime/graphics/backend/common/render_backend.h)
- [engine/runtime/graphics/backend/opengl/opengl_backend.cpp](../../engine/runtime/graphics/backend/opengl/opengl_backend.cpp)
- [engine/runtime/graphics/backend/opengl/opengl_backend.h](../../engine/runtime/graphics/backend/opengl/opengl_backend.h)
- [engine/runtime/graphics/backend/opengl/opengl_command_recorder.cpp](../../engine/runtime/graphics/backend/opengl/opengl_command_recorder.cpp)
- [engine/runtime/graphics/backend/opengl/opengl_command_recorder.h](../../engine/runtime/graphics/backend/opengl/opengl_command_recorder.h)
- [engine/runtime/graphics/backend/vulkan/vulkan_backend.cpp](../../engine/runtime/graphics/backend/vulkan/vulkan_backend.cpp)
- [engine/runtime/graphics/backend/vulkan/vulkan_backend.h](../../engine/runtime/graphics/backend/vulkan/vulkan_backend.h)
- [engine/runtime/graphics/backend/vulkan/vulkan_command_recorder.cpp](../../engine/runtime/graphics/backend/vulkan/vulkan_command_recorder.cpp)
- [engine/runtime/graphics/backend/vulkan/vulkan_command_recorder.h](../../engine/runtime/graphics/backend/vulkan/vulkan_command_recorder.h)
- [engine/runtime/render/CMakeLists.txt](../../engine/runtime/render/CMakeLists.txt)
- [engine/runtime/render/command/CMakeLists.txt](../../engine/runtime/render/command/CMakeLists.txt)
- [engine/runtime/render/command/render_graph_command_provider.cpp](../../engine/runtime/render/command/render_graph_command_provider.cpp)
- [engine/runtime/render/command/render_graph_command_provider.h](../../engine/runtime/render/command/render_graph_command_provider.h)
- [engine/runtime/render/command/render_graph_commands.commands.h](../../engine/runtime/render/command/render_graph_commands.commands.h)
- [engine/runtime/render/deferred_renderer.cpp](../../engine/runtime/render/deferred_renderer.cpp)
- [engine/runtime/render/deferred_renderer.h](../../engine/runtime/render/deferred_renderer.h)
- [engine/runtime/render/editor/gpu_profiler_view.cpp](../../engine/runtime/render/editor/gpu_profiler_view.cpp)
- [engine/runtime/render/render_graph/render_graph.cpp](../../engine/runtime/render/render_graph/render_graph.cpp)
- [engine/runtime/render/render_graph/render_graph.h](../../engine/runtime/render/render_graph/render_graph.h)
- [engine/runtime/render/render_graph/render_graph_executor.cpp](../../engine/runtime/render/render_graph/render_graph_executor.cpp)
- [engine/runtime/render/render_graph/render_graph_executor.h](../../engine/runtime/render/render_graph/render_graph_executor.h)
- [engine/runtime/render/render_graph/render_graph_inspection.cpp](../../engine/runtime/render/render_graph/render_graph_inspection.cpp)
- [engine/runtime/render/render_graph/render_graph_inspection.h](../../engine/runtime/render/render_graph/render_graph_inspection.h)
- [engine/runtime/render/render_graph/render_graph_observation.cpp](../../engine/runtime/render/render_graph/render_graph_observation.cpp)
- [engine/runtime/render/render_graph/render_graph_observation.h](../../engine/runtime/render/render_graph/render_graph_observation.h)
- [engine/runtime/render/render_graph/render_graph_observation_types.h](../../engine/runtime/render/render_graph/render_graph_observation_types.h)
- [engine/runtime/render/render_pass_declaration.cpp](../../engine/runtime/render/render_pass_declaration.cpp)
- [engine/runtime/render/render_profile.cpp](../../engine/runtime/render/render_profile.cpp)
- [engine/runtime/render/render_profile.h](../../engine/runtime/render/render_profile.h)
- [engine/runtime/render/render_profile_legacy.h](../../engine/runtime/render/render_profile_legacy.h)
- [engine/runtime/render/render_system.cpp](../../engine/runtime/render/render_system.cpp)
- [engine/runtime/render/render_system.h](../../engine/runtime/render/render_system.h)
- [engine/runtime/render/render_target.cpp](../../engine/runtime/render/render_target.cpp)
- [engine/runtime/render/render_target.h](../../engine/runtime/render/render_target.h)
- [engine/runtime/stats/performance_stats_command_provider.cpp](../../engine/runtime/stats/performance_stats_command_provider.cpp)
- [engine/test/support/fake_render_backend.h](../../engine/test/support/fake_render_backend.h)
- [engine/test/unit/render/CMakeLists.txt](../../engine/test/unit/render/CMakeLists.txt)
- [engine/test/unit/render/render_graph_observation_test.cpp](../../engine/test/unit/render/render_graph_observation_test.cpp)
- [engine/test/unit/render/render_profile_test.cpp](../../engine/test/unit/render/render_profile_test.cpp)
- [engine/test/unit/render/render_system_test.cpp](../../engine/test/unit/render/render_system_test.cpp)
- [engine/test/unit/runtime/performance_stats_command_provider_test.cpp](../../engine/test/unit/runtime/performance_stats_command_provider_test.cpp)
- [engine/test/unit/runtime/render_command_provider_test.cpp](../../engine/test/unit/runtime/render_command_provider_test.cpp)

### Plans, status and evidence

- [.spec/specs/render-graph-rg2.md](../../.spec/specs/render-graph-rg2.md)
- [.spec/journal/2026-11-29-render-graph-rg2.md](../../.spec/journal/2026-11-29-render-graph-rg2.md)
- [docs/status.md](../../docs/status.md)
- [docs/render/PLANS.md](../../docs/render/PLANS.md)
- [docs/render/TODO.md](../../docs/render/TODO.md)
- [docs/render/render_graph/overview.md](../../docs/render/render_graph/overview.md)
- [docs/render/render_graph/PLANS.md](../../docs/render/render_graph/PLANS.md)
- [docs/render/render_graph/TODO.md](../../docs/render/render_graph/TODO.md)
- [docs/render/render_graph/.plan/RG2.md](../../docs/render/render_graph/.plan/RG2.md)
- [docs/render/render_graph/.review/RG2.md](../../docs/render/render_graph/.review/RG2.md)

### Generated command inventory and usage

- [mcp/README.md](../../mcp/README.md)
- [mcp/command/index.json](../../mcp/command/index.json)
- [mcp/command/render.json](../../mcp/command/render.json)

Final tracked diff whitespace checks passed. New source/document files were
checked for trailing whitespace and final newlines; touched document links were
resolved locally. Only documentation changed after the final native/runtime
validation, so those results were reused under the optimistic validation policy.
