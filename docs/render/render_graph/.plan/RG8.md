# RG8 — Integrated Acceptance and Completion

- Status: proposed; no implementation acceptance claimed.
- Parent: [overview](../overview.md), [roadmap](../TODO.md), [program spec](../../../../.spec/specs/render-graph-completion.md).
- Dependencies: RG1--RG7 implementation/evidence; this checklist does not replace
  outstanding consumer-specific R5/R6/R7 gates.

## RG8.1 — Freeze a testable completion contract

Before source work, link each change to existing tests/consumers and record the
working-tree/executable baseline. Set image, memory, CPU/GPU and activation-hitch
thresholds from matched controls before trying candidate optimizations. Treat
existing test/GraphicsSmoke failures as separate open issues, not accepted noise.
Fix affected failures or document why they prevent stage acceptance.

The required first completion comprises safe main components, inspectable active
graphs, no-C++-rebuild supported composition, transactional activation, one
automatic instancing consumer, correct clustered lighting/fallback and structured
strategy experiments. A documented inconclusive optimization cannot be advertised
as a measured improvement. At least one real draw workload must show native draw
reduction and a measured target-cost benefit; clustering needs its own lighting
workload result and correct low-density behavior.

## RG8.2 — Map components to verification

| Plan | Pure/contract evidence | Live evidence |
| --- | --- | --- |
| RG1 | Dependency/failure/storage hazards, requirements, exports, binding and allocation rollback | Failure/recovery, submitted history, resize, reload and retirement on both APIs |
| RG2 | Dynamic measurement catalog, counter attribution, snapshots and timing identity | New/repeated/removed instances automatically appear in UI/exports; delayed samples survive reload |
| RG3 | Asset/Resource parsing, catalog, typed ports, deterministic lowering and parity | Existing pipeline feature routes work through external declarations |
| RG4 | Candidate state machine, supersession, ABI and ownership | No-rebuild edits, failed trial preserves last-good, repeated activation/close |
| RG5 | Eligibility, ordering, instance ABI, consumer preservation | Material/picking/motion/shadow parity; native draw and total-cost measurements |
| RG6 | Conservative cluster oracle, storage bounds and overflow | Brute-force image parity and light-list/CPU/GPU cost attribution |
| RG7 | Eligibility, experiment comparison, cancellation and rollback | Real explain/apply/measure/restore experiment |

Run affected tests and direct contract/consumer tests only. For example, the
existing graph slice is selected after rebuilding its target:

```powershell
cmake --build build --config Debug --target RenderPassScheduleTest -- /m:1
ctest --test-dir build -C Debug -N -R "RenderGraph(Test|FrameTest|BindingsTest|ExecutorTest|CompatibilityTest)"
ctest --test-dir build -C Debug -R "RenderGraph(Test|FrameTest|BindingsTest|ExecutorTest|CompatibilityTest)" --output-on-failure
```

Future parser/draw/light/Graphics changes expand that selection only to their
affected tests. Build affected targets serially, and inspect each ctest preview.
No full-suite run is implied; CI's complete suite remains unchanged.

## RG8.3 — Fixtures and runtime protocol

Retain checked-in canonical `level/sponza.level` with authored materials and
settled residency. Add small fixtures for repeated meshes, ordered transparency,
many lights, cluster boundaries/overflow and graph failure; fixture names/paths
are future implementation deliverables, not files claimed by this task.
Include existing Cornell/PT consumers where graph changes affect them.

Launch the matching Debug engine visibly outside the sandbox with Vulkan
validation enabled; verify its GLFW30 window is on the Default desktop. Use the
existing Runtime agent endpoint, command descriptors and pending/poll lifecycle.
Capture `base_color`, `scene_color` and relevant diagnostics under task-specific
`save/screenshots/validation/*.png`. Do not scrape Editor console or expose native
objects. Test OpenGL as well; unsupported paths report an explicit fallback.

The no-rebuild scenario records the executable identity, edits prepared external
composition/parameters, activates it, verifies a new definition/plan revision and
captures changed expected behavior without C++ build/restart. Follow with invalid
syntax, port mismatch, incompatible shader, allocation/recording failure, resize
while pending, rollback and orderly close. Validating a headless registry cannot
stand in for executing Render in the live application.

## RG8.4 — Matched performance and quality

Rebuild RelWithDebInfo and launch its matching executable outside the sandbox.
Do not disable Debug validation as a performance shortcut. Fix camera/replay,
viewport, actual raster/ray-query/PT mode, shader/pipeline revisions, admitted
lights/objects, texture residency, history/seed and warm-up. No concurrent builds
or tests during sampling.

Start the sampling design with at least three paired control/candidate windows;
freeze warm-up and frame counts after establishing residency and timing stability.
Report variance and median/p95 where meaningful, not a single FPS figure.
Attribute prepare/sort/assign/upload/record, GPU passes, total frame time, draws,
bindings, memory and activation overhead. Accept only improvements above control
noise within predeclared image/regression/memory limits. Retain rejected and
inconclusive strategy results without installing them as defaults.

## RG8.5 — Close documents and preserve boundaries

Record final source/working-tree state, validation commands/results, captures,
fixture manifests, effective capabilities and remaining limitations in execution
journals. Resolve RG0 findings with dated evidence in the review. Update this
program's TODO and affected R5 records without rewriting historical acceptance.
An agent should follow overview -> component -> tests/evidence without guessing
whether a feature is source-complete, runtime-accepted or only proposed.

Consumer-gated extensions remain outside first completion:

| Extension | Required trigger and additional proof |
| --- | --- |
| Memory aliasing | Measured peak-memory pressure, compatible physical descriptions, nonoverlap and alias barrier correctness |
| Pass fusion | Measured target bandwidth/overhead, compatible attachments/load-store rules and identical observable output |
| Async queues | Independent measured overlap, queue ownership/timeline/retirement contracts and a serial reference |
| Indirect/multi-draw | CPU submission bottleneck, compatible geometry, capability/count/argument contracts and scalar parity |
| GPU visibility | Culling cost evidence, conservative visibility oracle and temporal/disocclusion behavior |

- [ ] All required component exits and affected historical gates have evidence.
- [ ] Agent-driven composition and optimization flows are demonstrated live.
- [ ] Adding/removing/repeating registered pass instances automatically extends
  measurement coverage and every consumer, without profiler-specific code edits.
- [ ] Both backends have accepted output/lifetime behavior or explicit unsupported scope.
- [ ] Performance/quality claims identify matched work and retained measurements.
- [ ] Deferred extensions remain explicitly gated; no broad rewrite is required.

## Validation and remaining risks

RG8 requires the pure/contract, live correctness, visual/lifetime and matched
performance evidence mapped above. Documentation checks validate navigation and
scope only; no source acceptance follows from this planning record.

Risks: incomplete baseline attribution, hidden changes in effective RT mode or
residency, noisy timing windows, stale captures and cross-component invalidation.
An affected failing correctness gate blocks acceptance until diagnosed; record
environment failures separately from source failures and preserve skipped checks.
