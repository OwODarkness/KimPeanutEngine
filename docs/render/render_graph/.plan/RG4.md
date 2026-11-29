# RG4 — Candidate Activation, Reload and Recovery

- Status: native pipeline transactions implemented; scoped correctness verified.
- Implementation: [usage](../activation.md), [spec](../../../../.spec/specs/render-graph-rg4.md),
  [evidence](../../../../.spec/journal/2026-11-29-render-graph-rg4.md).
- Parent: [overview](../overview.md), [roadmap](../TODO.md).
- Dependencies: RG1 execution/lifetime, RG2 observations and RG3 CPU artifacts.
- Authoring prerequisites and agent loop: [RG3.5](RG3.5.md), [RG3.6](RG3.6.md).

## Owner and lifetime boundary

The implemented path uses isolated complete DeferredRenderer generations. Each
has its own exports, TAA/PT histories, shadow caches and AS state; immutable
prepared assets and existing mesh/material resolution remain shared. One retained
bank supports rollback. Completed submission serials include trial presentation
reads before retirement. Extent or epoch changes invalidate retained rollback
state; extent safety does not rely on the caller also increasing its epoch.
GPU preparation is recording-thread work; CPU validation
retains RG3.6's bounded immutable workers. This favors recovery over fine-grained
state reuse. Shader/catalog hot reload and automatic file watching are not
advertised; explicit source capture/validation/activation is available now.

Asset/Resource prepare immutable candidate artifacts off the recording path.
Render owns semantic candidate state, compatibility and activation. Existing
pass owners own their candidate/active caches and histories. Graphics prepares
and retires physical objects; Runtime queues requests to the appropriate thread.
Keep lifecycle translation outside Editor and avoid a global writable state bag.

Active/candidate/last-good state belongs to a renderer or dedicated test context.
Requests identify that context, selected root, complete source-closure revision
and expected active revision. Immutable definitions may be shared; histories,
callback state, target banks and activation decisions are not process-global.
A shared fragment edit prepares candidates only for explicitly targeted contexts.

## RG4.1 — Define the activation state machine

```text
requested -> CPU prepared -> semantically validated -> GPU prepared
          -> ready -> trial frame -> active/last-good
          \-> rejected or superseded
trial failure -> failed candidate retained for diagnosis -> last-good continues
old generation -> retained rollback window -> serial-safe retirement
```

Use explicit candidate IDs, source/expected-active revisions, hashes, diagnostics
and request IDs. Reject stale expected revisions. Coalesce obsolete file-change
requests before expensive preparation while retaining a terminal status for each.
No partial JSON parse or file-write event mutates the live graph.

Use RG3.6's dependency/impact report to reuse matching parse/type results and
schedule necessary full checks on bounded immutable snapshots. local_valid or
pending status cannot authorize a trial. A newer source closure, catalog ABI,
provider/device/extent epoch supersedes incompatible results before publication.

## RG4.2 — Prepare and preflight

1. Resolve catalog entries, dependencies and effective capabilities against the
   actual device/mode. Compile without GPU work, then enqueue owner-specific
   resource/pipeline preparation on the required thread.
2. Check descriptors, imports, shader interfaces, memory budget and required
   output coverage. Tag extent/device/shader epochs; resize or reload during
   preparation triggers revalidation or supersession.
3. Reuse state only when an explicit compatibility signature proves it safe.
   History signatures include algorithm/parameter/shader/output semantics;
   pass IDs alone never establish compatibility.
4. Candidate preparation failure releases candidate-owned work through Graphics
   without invalidating active caches. Keep a packaged known-good definition
   processed by the same data path; do not retain an independent C++ schedule.

Modular sources must be resolved before preflight. Native singleton/history
constraints apply across the composed graph. Public component interfaces do not
prove compatibility of physical extents, aliasing, descriptors or side effects.
TAA history_weight_scale changes require an explicit history decision even though
the parameter is scalar and its source can be validated quickly.

## RG4.3 — Trial and publish coherently

Select a candidate at a safe frame boundary, before frame imports/commands are
captured. One frame pins the definition, catalog, parameter snapshot, shader
artifacts and physical bindings together. Never swap callbacks under recording.

Atomic pointer publication does not undo GPU writes. Before claiming rollback:

- Isolate candidate exports and incompatible histories until the trial frame's
  required output and backend submission are accepted.
- Retain last-good outputs/state while candidate recording can fail. Candidate
  AS builds or persistent updates cannot mutate objects needed by last-good
  replay unless compatibility/recovery is proven by the resource owner.
- Defer irreversible/external side effects until acceptance, or reject candidates
  whose side effects cannot satisfy the transaction contract.
- On trial failure, present/retain the prior accepted output according to the
  application failure policy; do not claim a partial candidate image is accepted.

Promote only after required recording and submission acceptance; distinguish that
from GPU completion and later device failure. Runtime reports candidate revision,
last-good revision, trial outcome and acceptance state explicitly.

## RG4.4 — Retire and recover

Retain old CPU plans/callback instances while borrowed frame views exist. Retire
old GPU objects through their existing owners after the newest referencing
submission completes and the bounded rollback window ends. Do not introduce
per-reload WaitIdle as the normal publication mechanism.

Runtime rollback restores a compatible retained generation or prepares its
definition again. Parameters/history restore as a coherent version; invalidated
history is explicitly reset. Device loss follows the application's device-recovery
policy and is not solved by graph rollback. Bound candidate and retired memory.

## RG4.5 — Commands and evidence

Implemented commands: `render.pipeline.describe`, `render.pipeline.validate`,
`render.pipeline.test`, `render.pipeline.activate`, `render.pipeline.status` and
`render.pipeline.rollback`. They use Render-owned native macros and the generated
catalog. MCP's `pipeline_runtime` routes live requests to the same implementation;
the offline CLI remains GPU-free. See [usage](../activation.md) for process-local
tickets, expected identities, budgets and explicit runtime status polling.
Runtime/Asset resolves authorized sources; requests use context/candidate IDs and
expected root/active revisions. Validation is GPU-free; preparation, trial and
capture may return pending through existing polling. The CLI and MCP share result
contracts instead of separate validation/publication implementations.

A test is a bounded candidate experiment with an explicit fixture/frame budget,
candidate-tagged observations and a restoration outcome. It never silently
persists activation or edits the shared default. Use a warm dedicated test session
first; a general multi-view Editor is not required. File watching requests the
same transaction, never a separate reload path. See RG3.6 for source discovery,
dependency-aware checks, recipes and latency evidence.

First deliver a stateless SSAO trial with isolated exports. Then add owner-scoped
TAA history and PT/AS isolation/recovery before advertising those live edits.
An unsupported isolation path rejects the candidate or uses a declared cold path;
successful parsing or atomic pointer replacement is not rollback evidence.

## Validation and exit

Pure lifecycle tests cover supersession, stale revision, invalid definition,
allocation failure, incompatible history and teardown. Existing command tests
cover pending/terminal status and no direct recording-thread mutation.

Visible Debug Vulkan/OpenGL checks exercise a valid parameter edit, valid topology
edit, bad shader ABI, preparation failure, injected required-pass failure, resize
while pending, repeated reload and close. Verify last-good output, history rules,
resource counters and retirement. Capture/poll through Runtime under the repository
validation path; do not inspect backend objects through an agent command.

RelWithDebInfo measurements compare startup, first-frame activation hitch,
steady-state frame time and candidate/retired memory under matched conditions.

- [x] A failed candidate leaves a coherent usable last-good generation within the pinned native/catalog scope.
- [x] Successful data edits change the running pipeline with executable identity unchanged.
- [x] Frame-scoped generations pin supported native callbacks, parameters, shaders and bindings; unsupported dependency changes reject.
- [x] Pending/old generation owners and serial retirement have scoped unit/runtime evidence.
- [x] A bounded warm edit/test loop uses no C++ rebuild or process restart;
  cross-context edits, stale revisions and failed trials preserve last-good state.

The journal distinguishes final checks from earlier corrected evidence. Wider
texture/provider replacement stress, shader hot reload, automatic watching and
fine-grained owner reuse remain follow-ups. Optimized A/B/A measurements record
activation/memory cost and timing variation; they establish neither a speedup nor
a universal no-regression guarantee. They predate the final texture/extent
corrections; final matched startup/performance acceptance remains open.
Automated recipe fixture/capture execution is also separate from the bounded
native trial. Device-loss recovery stays application-owned.

Risks: shared mutable imports, live descriptors, concurrent resize and history
invalidation. A candidate requiring unbounded duplicate memory must be rejected
or explicitly choose a documented cold activation path before execution.
