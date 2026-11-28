# RG1 — Main Component Implementation Review

- Date: 2026-11-28.
- Decision: current-consumer source implementation complete; scoped correctness
  verified. Full RG1 / historical R5 acceptance remains open for the gates below.
- Baseline: `6c66fda` plus this task's uncommitted Render/Graphics changes;
  unrelated Editor/Audio changes were preserved.
- Scope: [RG1 plan](../.plan/RG1.md), [RG0 baseline](RG0.md),
  [execution journal](../../../../.spec/journal/2026-11-28-render-graph-rg1.md).

## Resolution against the baseline

| Finding | Current resolution | Evidence |
| --- | --- | --- |
| RG0-F1 prerequisites | Compiled reasons distinguish content/preserving/explicit success from storage order. Failed prerequisites block consumers, including an unrequested required terminal. | Compiler/frame regressions; native injected PT failure retains dependent skips |
| RG0-F2 storage | Old-version readers precede overwrite after liveness; impossible orders and mutable physical aliases fail. Versions share one allocation. | Ordering/cycle, discard liveness and binding regressions |
| RG0-F3 requirements | Every declared intent is retained. Texture/buffer/AS stage reaches Graphics; writes and changed reader stages cannot use read-only elision. | Scope/stage regressions, native smoke, Vulkan runs with zero VUIDs |
| RG0-F4 recording | Admitted binding/draw failure fails its pass. Exceptions close recording brackets. Failed outputs do not enter application fallback views. | Fake rejection/exception tests; native PT failure/recovery |
| RG0-F5 declarations | Checked recorder validates descriptor scopes/access and declared AS/buffer groups; shadow uses it. Typed frames reject unchecked cursor adapters. Retained external reads are explicit native ABI contracts. | Descriptor/attachment/storage/adapter regressions and consumer tests |
| RG0-F6 exports | Unproduced texture/buffer exports fail compilation. | Negative export regressions |
| RG0-F7 semantics | First transition context is retained, reuse is distinct, dependency reasons survive compilation and stage intent is authored correctly. | Reuse/error/stage tests and Runtime outcomes |
| RG0-F8 coverage | Metadata coverage includes all 1,024 current variants. | Rebuilt RenderGraphTest |

RG0-F7's dynamic explanations, culling/export provenance interfaces and
RG0-F9's automatic measurements remain RG2 work. Existing fixed profiler arrays,
manual per-pass work accumulation and inspector enumeration were not presented
as an automatically extending observation system by this change.

## Ownership and lifetime

The existing compiler, cursor, bindings and executor own graph semantics and
execution. Target/history/pass owners retain layouts, algorithms and cache state.
The checked recorder is local to one pass callback. Common descriptor descriptions
are immutable creation metadata; storage access is a native pass ABI declaration,
not proof of shader instructions. The external host presentation callback has a
separate application contract.

GPU allocation, native state and retirement stay in Graphics. Borrowed target
wrappers do not destroy imported or pooled storage. Abort/destruction returns
leases; backend serial quarantine establishes GPU-safe reuse. Shadow and AS cache
validity now joins scene/TAA/PT submitted-frame acceptance. Normal failed recording
still unwinds through submission of already recorded work; graph rejection does
not pretend those transitions were rolled back.

Full checks run when graph/physical identities change. Four exact certificates
cover alternating history/frame-slot bindings without hash-collision acceptance.
Native generational/readiness checks remain immediate. No new worker, scheduler,
Asset/Render dependency or backend-native Render type was introduced.

## Validation inspected

- Serial Debug builds: RenderGraphTest, RenderSystemTest, RenderPassScheduleTest,
  GraphicsContractTest, KimPeanutEngine and GraphicsSmoke passed.
- Scoped integration selection: **141/141** passed. After the final adapter guard,
  the affected executor/lifecycle/renderer selection passed **39/39**, including
  its new regression: **142 distinct tests** across these selections.
- Native GraphicsSmoke: Vulkan/OpenGL, six frames per API, passed. Expected
  rejected-geometry probes were logged; no Vulkan VUID was found.
- Visible Default-desktop Sponza: Vulkan PT, raster/query, SSAO/TAA/fog,
  independent capture/viewer demands, resize/reload, minimize/restore and shutdown
  passed. Captures were exported through Runtime capture/poll. OpenGL raster and
  feature/resize/reload/capture checks passed with no error log entries.
- Vulkan injected failure at Sponza frame 2090 retained PT `failed`, tone map and
  external terminal `skipped_dependency`; later frames executed and accumulated.
  Corrected Sponza log: **zero VUIDs**. Shutdown reported zero AS/pipeline/binding/
  address-table/temporary-build ownership remaining.
- Final build on `level/r7_raster_fixture.level`: PT and raster/query with AO/TAA/
  fog passed; injected frame 1623 recovered. Default desktop / visible GLFW30 /
  foreground identity verified; **zero VUIDs**, clean teardown.
- Matching 785x409 albedo captures: mean absolute RGB channel difference
  **0.03344/255**, p95 absolute channel difference **0/255**. This is current
  cross-backend evidence, not the historical R5.0 regression baseline.
- Final placement and scoped whitespace checks passed. No full repository CTest
  or performance sampling was run.

## Open gates

1. **Cornell fixture availability:** `asset/level/cornell_box.level:14` references
   `model/cornell-box/cornell-box`, absent from the current archive. Startup failed
   before Render could bootstrap. Source assets were not changed to bypass it.
2. **Native allocation/submission failures:** graph seams have allocation,
   transition and recording rejection coverage; deterministic native AS preparation,
   partial native allocation, prepared-batch mismatch/reuse and device/queue failure
   recovery are not fully proven. Native submission failure requires backend
   recovery; no transactional physical-state rollback was added.
3. **Transient buffers:** descriptions and checked imported groups exist. General
   storage-buffer provisioning stays gated by the RG6 consumer/common compute and
   storage contracts. No unused buffer pool was introduced.
4. **Historical acceptance/performance:** matched R5.0 image tolerances and
   RelWithDebInfo p50/p95 comparisons remain open. Debug runs establish correctness
   only. No speedup or performance non-regression is claimed.

These limits keep the broad exit open; they do not erase the scoped passing
evidence or authorize RG2--RG8 implementation.
