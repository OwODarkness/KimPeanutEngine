# RG4 execution journal — 2026-11-29

- Baseline: d1f8fd7 plus seven unrelated MCP startup-lifecycle working-tree files.
- Contract: [spec](../specs/render-graph-rg4.md), [stage](../../docs/render/render_graph/.plan/RG4.md).
- Status: scoped native transaction correctness verified; broader acceptance
  limits are recorded below. No RG8 integrated acceptance is claimed.

## Investigation and ownership

The existing prepared-catalog update destroys the active scene renderer before
promotion and can only rebuild a previous catalog. It is not a transaction over
last-good GPU state. RG4 instead extends DeferredRenderer with immutable artifact
injection and completion-certified cleanup. PipelineActivation owns candidate,
rollback and retired renderer banks. RenderSystem retains orchestration and
selects the accepted presentation source. RuntimePipelineWorkflow retains CPU
ticket/artifact ownership and forwards only completed local scene-frame tickets.

Backend submission-completion reporting extends the existing serial seam.
Vulkan forwards fence-derived completion; OpenGL tracks nonblocking GL fences.
FrameContext reuses its existing safe-slot descriptor invalidation mechanism.
No Editor dependency, native GPU type in Render, or Render-side file IO is added.

Falcor RenderGraph.cpp was inspected through GitHub (blob
d30bbb3502bbfa06616934b91260162547c492e3). Its in-place pass recreation and
executable replacement are not evidence for GPU rollback. Independent mutable
owners were chosen here; preparation cost is measured separately from steady state.

## Initial validation corrections

The first targeted build found a missing Extent2D declaration in the new public
controller header. Corrected the header before retrying. Test doubles use the
existing FakeBackend completion probe rather than inheriting its final class.
No full-repository CTest has been requested or run.

## Focused checks and initial visible Vulkan evidence

- Initial affected CTest selection: 70/70 passed; GraphicsContractTest: 31/31.
  The observation correction subsequently passed its 29 affected controller/
  workflow cases. Later retirement/completion regressions require the final run.
- MCP live-dispatcher unit checks: 4/4 passed; Python syntax check passed.
- First runtime invocation used the offline root spelling in a startup Asset
  argument and failed source loading. Correct spelling is
  `--render-pipeline pipeline/raster.renderpipeline`; offline workflow roots
  remain relative to `asset/pipeline`. This was an invocation correction.
- Visible Debug Vulkan R7 run PID 36916 exercised a three-frame TAA parameter
  test/restoration and SSAO topology activation/rollback. CPU validation showed
  16 passes; live stats confirmed the added `ssao_filter_extra` draw and GPU
  timing without fixed-profiler edits.
- Its first-frame candidate report incorrectly serialized the collector's older
  completed-GPU frame. RenderSystem now supplies the candidate's own recording
  snapshot, with explicit frame/generation/submission identity and pending GPU
  timings. This corrects evidence attribution, not topology activation.
- Final-observation Debug Vulkan R7 run PID 5172, GLFW30/Default/visible, confirmed
  required-pass failure restoration, a 16-pass candidate including the executed
  extra SSAO instance, explicit rollback, and resize supersession after 28 accepted
  trial frames. Native stats reported hybrid ray-query mode with TAA active.
  Failure injection remained a failed graph while retained-image presentation
  kept the application rendering. No VUID/Validation Error was found in its logs.
- Final same-pose captures `rg4-vulkan-final-restored-20261129.png` and
  `rg4-vulkan-final-topology-20261129.png` were inspected at 1201x655. RMS channel
  differences were 2.33/2.30/2.23 on 0–255 values; the filter was intentionally
  changed, so this is continuity evidence, not an unchanged-image assertion.
  Earlier captures from separate checkpoints differed substantially and are not
  used as matched visual comparison evidence.
- The currently loaded typed screenshot helper used a removed native command;
  captures used `execute_engine_command(render.screenshot)` and polling through
  MCP. No raw socket or backend-object inspection was used.
- Ten repeated two-frame warm Vulkan tests restored the original revision. The
  loop was stopped during source review: retained output images are also read by
  trial presentation, so backup retirement must include those submission serials.
  Added that accounting and a targeted regression. Also reset per-candidate GPU
  completion whenever a later trial submission replaces the previous serial.
  These ten iterations precede those fixes and are diagnostic, not final exit
  evidence. No Debug timing is a performance acceptance result.

## Reuse and resource review

FrameContext's existing descriptor invalidation runs at safe slot reuse. Its
material constants already use UpdateStableUniform with stable material keys,
so generation invalidation reuses uniform allocations rather than growing one
material allocation per reload. PT binding-cache matching includes uniform
offset/range. Old renderer banks retain callback captures and CPU artifacts;
Graphics retains any additional native retirement quarantine.

## Recovered later evidence and limits

Continuation found final evidence that had not been added to this journal:

- `build/rg4-acceptance-tests.log`: 89/89 affected cases passed;
  `build/rg4-admission-tests.log`: 44/44 later admission/lifecycle cases passed.
- `build/rg4-python-tests.log`: 10/10 live dispatcher and offline workflow
  checks passed. `build/rg4-graphics-contract.log`: 31/31 passed. Their inputs
  were unchanged by the continuation's extent-only controller fix.
- `build/rg4-warm-gpu-evidence.json`: Debug OpenGL PID 7952, R7 raster fixture,
  executable SHA-256 `830FC546B2769BA1BF22E08F4B5B4A9094C37D96668648864BC6C3436C68B84E`.
  All twenty two-frame GPU tests report `tested`, `last_good_restored`, the
  original active revision and zero retired generations at each recorded poll.
  A separate injected failure restored last-good; topology activation succeeded.
  Preparation ranged 88.46--209.82 ms in Debug; this is diagnostic timing only.
- Existing OpenGL baseline/topology/restored captures, Vulkan PT capture and
  canonical Sponza base-color/scene-color captures remain under
  `save/screenshots/validation/rg4-*20261129.png`. The PT session's native log
  (`20.54.52`) records isolated history creation, an execution failure, later
  continued rendering and history release. It is supplemental evidence, not a
  replacement for candidate-tagged reports.

The optimized A/B/A record is `build/rg4-performance-evidence.json`: rebuilt
RelWithDebInfo, Vulkan, normal optimized validation policy, canonical Sponza,
`raster.renderpipeline`, actual `hybrid_ray_query`, 1201x655, camera position
(10.80743, 1.59222, 0), 81 texture dependencies resident and thousands of warm
frames. It records baseline d1f8fd7 plus the then-current RG4 working tree and
executable SHA-256 `2B2E0BD2488957A9F0B90566C8A6F4B203C9DA6CCE7DE637C97C22F398A888E1`.
Each phase used sixteen sparse completed-frame MCP samples without concurrent
builds/tests, in an uncontrolled desktop session:

| Phase | CPU p50 / p95 ms | GPU p50 / p95 ms | Local usage bytes | AS bytes |
| --- | --- | --- | --- | --- |
| Original | 4.89 / 6.88 | 4.15 / 5.36 | 2204094464 | 727596928 |
| Candidate | 5.32 / 8.07 | 4.14 / 5.27 | 3032141824 | 1455193856 |
| Restored | 4.79 / 7.35 | 5.14 / 6.91 | 2206191616 | 727596928 |

The candidate's preparation was 29.98 ms and first reported frame CPU time
53.96 ms, separate from steady-state samples; reserved duplicate memory was
860541623 bytes. GPU timing drift after restoration prevents a no-regression
claim. This record predates the final texture-epoch and extent-only corrections;
it documents the isolation tradeoff, not final-revision performance acceptance.
Matched startup and end-to-end edit/capture latency remain unmeasured.

## Continuation: extent ownership correction

Operation/acceptance: invalidate a retained rollback bank whenever its physical
extent changes, independently of a caller's environment epoch; keep its output
alive until the latest referencing serial completes.

Inspected `PipelineActivation::BeginFrame`, `Restore`, `CompleteFrame`,
`RenderSystem::RequestSceneRenderTargetExtent` and existing lifecycle tests.
The frame orchestrator already advances its epoch on resize, but the controller
also receives extent explicitly and must enforce its own compatibility boundary.
Its backup invalidation previously required a changed epoch as well. Reused the
controller's retirement queue, removed the redundant backup epoch and invalidated
on either extent or epoch change. No new abstraction, dependency or GPU owner.

`ExtentChangeInvalidatesRollbackWithoutRelyingOnAnEpochBump` reproduced the bug
before the fix: rollback stayed available and no owner was queued for retirement.
The first invocation against the older test binary selected zero tests and is
not passing evidence; after building, the new test failed as expected in
`build/rg4-resize-regression-before.log`.

Placement before/final: `build/rg4-resume-placement-before.log` and
`build/rg4-resume-placement-final.log`, using
`./tools/agent/placement.ps1 -Pattern
'PipelineActivation|GetCompletedSubmissionSerial|ExecutePipelineTransaction'`.
Structural checks passed; semantic review retained Render ownership, local
budget/dependency helpers and backend-only completion reporting.

Validation level: 4, bounded to the changed lifecycle and direct consumers.

```powershell
cmake --build build --config Debug --target RenderSystemTest PipelineWorkflowTest RenderGraphTest RenderSubmissionContractTest RenderSubmissionExecutionTest GraphicsContractTest -- /m:1
cmake --build build --config Debug --target RenderSystemTest PipelineWorkflowTest RenderGraphTest KimPeanutEngine -- /m:1
ctest --test-dir build -C Debug -N -R '^(PipelineActivationTest|PipelineWorkflowTest|RenderSystemLifecycleTest|RenderSubmission|RenderGraphExecutor|RenderGraphInspection|RenderPipelineCommand)'
ctest --test-dir build -C Debug -R '^(PipelineActivationTest|PipelineWorkflowTest|RenderSystemLifecycleTest|RenderSubmission|RenderGraphExecutor|RenderGraphInspection|RenderPipelineCommand)' --output-on-failure
```

Builds passed. Preview selected exactly 90 lifecycle, workflow, submission,
executor and inspection cases; 90/90 passed in 17.00 seconds. Logs:
`build/rg4-resume-final-build.log`, `build/rg4-resume-final-tests-preview.log`,
`build/rg4-resume-final-tests.log`. No full-repository CTest was run.

## Final-revision Vulkan Sponza check

MCP-launched Debug Vulkan PID 9740 used canonical `level/sponza.level` and
`--render-pipeline pipeline/raster.renderpipeline`; normal Vulkan validation
remained enabled. Final executable SHA-256:
`FF0B131FDE2BF9CF8AC58A5BAB568B9A1ED05EC4F1F4886FF45C49F7C347819B`.
Native window enumeration verified GLFW30, visible, desktop `Default`, and
foreground-window equality. No backend object inspection or raw IPC was used.

Native MCP commands confirmed all texture dependencies resident, actual
`hybrid_ray_query`, TAA history valid and a 1201x655 viewport. A three-frame TAA
overlay test restored the original revision. Required-pass failure restored
last-good; a subsequent activation and explicit rollback succeeded. Candidate
observation frame 3417 matched its report's frame. All reported GPU completions
were kept distinct from submission acceptance.

A later activation retained rollback until `window.resize` changed the actual
viewport to 679x375 and epoch 4. The retained bank became unavailable, retirement
drained to zero (four generations retired total), and an explicit rollback
returned `rejected`, code `rollback`, diagnostic `no retained generation`.
The accepted renderer continued producing an exported image.

`build/rg4-resume-runtime-evidence.json` stores the compact native reports.
Inspected captures: `rg4-resume-vulkan-baseline-scene_color.png`,
`rg4-resume-vulkan-baseline-base_color.png`,
`rg4-resume-vulkan-restored-scene_color.png`; candidate and resized captures
are also retained. All are below `save/screenshots/validation/`.
Authored textures and scene continuity are visible. Camera poses varied between
captures, so they do not certify matched pixel parity. No VUID/Validation Error
appeared in the session's stdout/stderr logs. MCP's loaded readiness helper
reported a first-frame-query error despite native `stats` and pipeline status
returning accepted frames; direct native commands through MCP supplied evidence.
The bridge's `stop_engine` terminates its child, so that stop is not graceful
shutdown validation.

## Final-revision OpenGL check

Debug OpenGL PID 25320 used the R7 raster fixture and the same final executable.
Its GLFW30 window was verified visible on `Default`. A three-frame TAA trial
reported `tested`, `last_good_restored` and zero retired generations. A fresh
ticket then activated successfully and retained the rollback bank. Native
reports are in `build/rg4-resume-opengl-evidence.json`.

`rg4-resume-opengl-restored-scene_color.png` was exported under the validation
capture directory. To test actual teardown, sent WM_CLOSE only to PID 25320's
verified GLFW30 window on `Default`, with rollback still available. The process
exited; its native stdout log records cleanup of both renderer banks. This is
normal-close evidence, distinct from the earlier bridge termination. No OpenGL
error appeared in its stderr log. The bridge retained a stale connection after
normal exit and required disconnect before the next launch; no transport source
was changed for that unrelated lifecycle behavior.

## Final-revision Vulkan PT and normal close

Debug Vulkan PID 33552 used `level/r7_raster_fixture.level` with
`--render-pipeline pipeline/path_tracing.renderpipeline`. GLFW30 was verified
visible on `Default`; native stats confirmed actual `path_tracing`, resident
textures and advancing accumulation (982 baseline samples, 1125 at the later
activated checkpoint). These were immutable revalidated compositions of the
same PT root, testing generation isolation rather than a new PT algorithm.

A three-frame test restored original revision `11fb4184833b98e0`; its reservation
was 133082935 bytes and retirement drained to zero. Required-pass failure in a
fresh ticket reported `failed` and `last_good_restored`. A third ticket activated
successfully with rollback retained; stats showed PT active and TAA inactive.
Inspected `save/screenshots/validation/rg4-resume-vulkan-pt-active.png` and the
final OpenGL restored image. Neither is used as cross-backend pixel parity.
Native reports/stats: `build/rg4-resume-pt-evidence.json`.

Sent WM_CLOSE to PID 33552's verified GLFW30 window while both generations were
retained. The process exited normally. Its stdout log records both two-target
PT history banks released with zero remaining, then the Vulkan teardown
snapshot: AS=0 (pending=0), pipelines=0, binding sets=0 (pending=0), address
tables=0 and temporary build batches=0. No VUID/Validation Error appeared in its
stdout/stderr logs. Both final validation engines were closed; no test process
was left running.

## Completion file scope and final checks

This continuation changes `engine/runtime/render/pipeline_activation.cpp` and
`engine/test/unit/render/pipeline_activation_test.cpp` for extent invalidation,
plus indentation only in `engine/runtime/runtime_global_context.h`. The runtime
checks used the final semantic C++ revision; the later indentation cleanup does
not change its behavior. Documentation updates are this journal,
`.spec/specs/render-graph-rg4.md`, `docs/status.md`, and render-graph
`.plan/RG4.md`, `.plan/RG3.6.md`, `TODO.md` and `agent_workflow.md`.

The inherited RG4 implementation also spans the focused controller/header and
`render_system_pipeline.cpp`; DeferredRenderer/RenderSystem and CMake wiring;
common/Vulkan/OpenGL backend completion reporting; Runtime pipeline workflow and
global composition; native command declarations/catalogs; fake backend and
workflow tests; MCP live dispatcher/test and usage/architecture documentation.
Existing startup-lifecycle changes in shared MCP files were preserved.

Final structural placement and `git diff --check` passed. A local-link check
covered 546 links in the spec, journal, status, usage, roadmap and stage docs,
with no missing files. Full repository CTest was skipped by contract; unchanged
Graphics/Python results were reused. No source/build blocker remains within the
scoped native transaction contract. The broader unverified paths above remain
explicit follow-ups, not passing evidence.

## Remaining acceptance boundary

The implemented contract is explicit activation of validated native compositions
against a pinned prepared catalog. Full-generation isolation resets candidate
histories and duplicates targets/AS; finer compatible-owner reuse remains open.
The memory limit bounds a conservative reservation, not driver allocator usage.
Broader texture/provider replacement stress and shader ABI/hot-reload acceptance
are not closed by shader-dependency rejection tests. Device loss remains owned
by application recovery. Offline helpers remain GPU-free.

Live `test` does not automatically load recipe fixtures, enforce recipe warm-up/
sample windows or capture probes. The static recipe metadata still describes
CPU-only certification; do not treat a live transaction's availability as
complete recipe execution. Final matched performance/startup/latency acceptance
and RG8 integration remain open. Unrelated MCP startup-lifecycle and Shader
Sandbox changes were preserved.
