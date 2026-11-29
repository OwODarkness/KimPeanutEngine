# RG3.6 — Agent Discovery, Focused Validation and Fast Tests

- Status: CPU workflow implemented and scoped correctness verified, 2026-11-29;
  RG4 supplies scoped native GPU trials and warm-loop evidence. Automated recipe
  capture and matched end-to-end latency acceptance remain open.
- Structure/ownership: [RG3.5](RG3.5.md). Parent: [RG3](RG3.md).
- Transactions: [RG4](RG4.md). Roadmap: [TODO](../TODO.md).

## Outcome

An agent can find the file and interface for one component, make a supported
edit, check its affected contracts, test an image/measurement result and keep or
revert it. After warming a test session, routine data edits require neither a
C++ build nor a process restart. Each result identifies exactly what was checked.

Baseline 3cedc7c exposed native contracts and whole-input compilation. The
implemented index, impact, revisioned CPU candidates, bounded checks and shared
CLI/MCP contract are documented in [agent workflow](../agent_workflow.md).
Evidence: [review](../.review/RG3.6.md),
[journal](../../../../.spec/journal/2026-11-29-render-graph-rg3.6.md).
Candidate GPU transactions and component GPU trials still require RG4.

## RG3.6.1 — Build an offline component index

Extend KimPeanutPipeline and the Asset/Resource source path with a persistent,
machine-readable index under generated `save/render_pipeline/` storage. Read
pipeline sources and a matching native-catalog snapshot without launching the
engine. Rebuild that snapshot only when its native ABI/build identity changes.

Fingerprint static contracts separately from runtime factory availability and
ephemeral context IDs. An offline metadata-only catalog must be comparable with
the corresponding runtime ABI while still reporting that it cannot record GPU work.

For each root/component/qualified leaf, expose:

- Owning file, JSON pointers, Asset/revision identity and instantiation chain.
- Public ports, write targets, native layout/provider constraints, predicates,
  parameters, ranges, defaults and effective override origins.
- Direct dependencies, known root consumers, affected recipes and native owner
  capacity. State the configured Asset-mount/root discovery coverage explicitly.
- Revision compatibility of the index/catalog and active versus edited source;
  a stale index is not authoritative evidence about the current candidate.

Implemented CLI operations through `--request <JSON>` or the warm `--serve`
JSON-lines interface: `catalog`, `index`, `describe`, `consumers`, `impact`,
`validate`, `status`, `recipes`, `test-recipe` and `discard`.
One describe query should tell an agent where and how to edit SSAO/TAA; reading
DeferredRenderer or the complete production declaration is not a prerequisite.

## RG3.6.2 — Classify edits and reuse evidence

Introduce explicit native parameter impact metadata. Unknown impact is
conservative. Do not assume every scalar changes only a uniform: parameters can
affect topology, resources, shader specialization, history or side effects.

| Change | Immediate/focused work | Required work before use |
| --- | --- | --- |
| Same immutable input revision | Cheap revision/readiness/epoch checks; reuse validated artifacts | Reuse the matching accepted certificate |
| Known recording-only parameter | Parse changed source; validate schema/range/forwarding and binding snapshot | Reuse structure only if native impact metadata proves compatibility; publish a new immutable generation |
| History-affecting parameter, including TAA history weight scale | Above plus native history compatibility/reset decision | RG4 owner preparation and coherent history transition |
| Internal edge, pass, predicate, target or export change | Validate changed fragment/interfaces; reuse unchanged parsing/native contracts | Complete assembled affected-root compilation, hazards/liveness and required output checks |
| Public interface change | Check direct consumers and propagate transitive invalidation | Full affected-root check plus relevant consumer recipes |
| Shader/native ABI, provider layout, device or extent epoch change | Invalidate applicable compatibility claims | Required ABI/resource/preflight work and affected backend checks |

Cache parse/type/preparation results against immutable source closure and interface
revisions, native contract ABI, schema/compiler version and relevant configuration.
Resource/GPU certificates additionally depend on device/extent/shader/provider
epochs and owner compatibility. Hashes index caches; verify matching input
identity/signatures rather than treating the existing diagnostic FNV key as proof.

Keep reverse dependency edges in the source index. Changing one fragment
invalidates its known consumers; unchanged unrelated roots retain their evidence.
Unknown/stale discovery coverage must be refreshed or widen validation within the
selected source closure before claiming coverage. Do not scan the project or
repeat static native catalog validation on every frame/draw/query.

Topology changes still need a complete assembled-graph check: two fragments can
alias the same HDR/history/AS storage and create cross-boundary hazards. Reuse
unchanged parsing/type results, not an unjustified local scheduling certificate.
If independent subgraph compilation is later desired, it needs a sound boundary
hazard/side-effect summary and a full-compiler equivalence test first.

## RG3.6.3 — Use optimistic foreground checks and bounded full checks

1. Run cheap parse/schema/interface checks on the edited immutable snapshot.
2. Report changed files/instances, invalidation reasons, required checks and
   reusable evidence. Use states such as local_valid_pending_graph, graph_valid,
   rejected and superseded; partial validity never authorizes activation.
3. Schedule expensive necessary assembled checks on the existing bounded worker
   infrastructure. Coalesce identical/superseded revisions and propagate terminal
   status to every request; never queue unbounded work from file-save events.
4. Continue the current accepted generation while checks are pending. A stale
   worker result cannot certify newer source, bindings or device/extent epochs.
5. Perform immediate memory/handle/thread safety checks on their owning thread.
   GPU preparation remains on the proper Graphics thread, not a parser worker.
6. After required results pass, activate/test through RG4. Avoid repeating those
   results unless their actual inputs change. If cache reuse is unavailable,
   report the coverage/cost rather than silently skipping required checks.

Report cache hits/misses, invalidation reasons, phase durations and checks
executed/skipped/pending. Add a cold/full comparison mode for compiler development
and CI/debugging; a mismatch invalidates cached evidence. Tests must inject stale
revisions and collisions so the shortcut cannot certify a different candidate.

Explain shadowed defaults and edits with no effective impact in the selected
context/mode. Include the Runtime setting/override snapshot in effective input
identity. Reuse image evidence only if its relevant rendering inputs still match;
changed observation identities or a new pass can still require measurement checks
even when the image is expected to stay the same.

## RG3.6.4 — Define reproducible focused recipes

Recipes bind a component to a real root/context and concrete input providers.
Fragments with no outputs can pass a static contract test but cannot claim image
or GPU acceptance from dummy imports. Initial GPU recipes use the existing
visible scene3d host/presentation contract; headless execution and a general
multi-view editor are not prerequisites.

Each recipe records root/component revision, backend, build/validation state,
fixture/camera, viewport, actual RT mode, history/reset policy, warm-up/residency,
sample bounds, requested exports/probes and expected measurements/acceptance.
Pin those facts and capture/submission/candidate identity in the result.

| Pilot recipe | Checks / reuse |
| --- | --- |
| SSAO raster | Examine `level/r7_raster_fixture.level` and existing R7 recipe data; verify archive/assets before use. Check AO exports, bounded values, new-pass work/timing and legal raw/filtered rewiring |
| TAA history parameter | Reuse existing R7 camera/motion facts and comparison logic; check warm-up, motion, camera cut, reset/recovery and the forwarded native parameter |
| PT branch | Use a verified small resident RT fixture when available; otherwise retain explicit Sponza coverage. Confirm actual PT dispatch, history, guide/output and injected failure recovery |
| Cross-component export | Verify transient output/presentation/capture lease and required output coverage |

Existing R7 fixtures reference imported models/HDR data; their filenames alone
do not prove a cheap, available fixture. If unavailable/too costly, add a bounded
deterministic primitive fixture through existing Asset preparation. Do not make
Sponza reload or high-sample PT convergence mandatory for every local edit.
Compare component, consumer and full production recipes as separate scopes.

Reuse the R6/R7 fixture/metric logic, not its legacy raw-socket transport as the
default. Runtime control uses MCP first; direct IPC remains the repository's
documented fallback. All visual launches stay outside the sandbox on Default;
captures stay in save/screenshots/validation/*.png. Fix/report lack of frame
progress instead of treating a timeout as a completed test.

## RG3.6.5 — Expose one edit–test workflow through CLI and MCP

The source edit uses the agent's workspace file tools or a revisioned experiment
overlay. Do not rewrite the shared packaged default to test a local idea. An
overlay targets a selected component instance/parameter, records its base closure
revision and remains inspectable; stale bases fail, with no hidden global override.

CPU discovery/validation/status/discard and recipe-input checks below are
implemented. GPU test/capture, activation and rollback remain RG4-gated:

```text
describe(context, component) -> source/interface/consumers/revision
edit feature source or create explicit instance overlay
validate(context, expected_revision, candidate_source) -> ticket + impact
status(ticket) -> required CPU/GPU checks and readiness
test(candidate, recipe, bounded frames) -> candidate-tagged captures/metrics
activate(candidate, expected_active_revision) or discard(candidate)
rollback(context, retained_revision) -> status
```

Reuse the native command registry/MCP adapter and RG4 pending-request lifecycle.
Define commands with module-owned macros and regenerate the offline command
catalog; CLI and MCP use the same preparation/compiler/result contracts.
Runtime resolves sources through Asset. Render never reads arbitrary paths or
parses transport payloads during recording. Keep every operation scoped to a
renderer/test context and candidate identity.

The first warm loop may run in a dedicated test engine session selected at
startup, avoiding a multi-view UI dependency. Keep that process/resident fixture
alive across edits. A test is a bounded experiment; it does not silently persist
activation or alter shared sources. GPU trial and restoration are gated by RG4,
including isolation of history, exports and AS side effects. Parameter-only
activation is not exempt from those lifetime/history rules.

Results include candidate/root closure revision, executable/native ABI identity,
source origin, validation scope and covered consumers, check status, actual mode,
capture frame/submission, delayed GPU availability, pass/resource diff, histories
reset/reused, memory/retirement state and restoration outcome. A late result may
belong to a superseded candidate; it never certifies the newest source implicitly.

## RG3.6.6 — Sequence, acceptance and latency evidence

Implement in this order:

1. RG3.5 selection/interfaces and SSAO/TAA pilot fragments.
2. Offline index/describe/impact and immutable-source cache instrumentation.
3. Focused CPU recipe validation and a cold/full equivalence path.
4. RG4 scoped candidate lifecycle and safe stateless SSAO trial; then isolated
   TAA/PT history and AS-owner coverage before extending supported live edits.
5. Warm MCP test/capture/results loop, then remaining production fragment migration.

Acceptance:

- [x] A local edit touches its owner source/overlay and identifies affected
  consumers without reading the complete production declaration.
- [x] Unchanged CPU revisions reuse required evidence; changed/stale inputs cannot.
- [x] CPU validity/pending checks cannot authorize activation; no publication route is exposed.
- [ ] Twenty bounded edits in a warm test session need zero C++ rebuilds and zero
  process restarts; rejected/superseded edits preserve the accepted generation.
  Twenty CPU edits passed in one helper process; the GPU trial gate remains open.
- [ ] The new instance appears automatically in CPU/GPU/work inspection with its
  owning file, qualified identity and exact candidate/frame association.
- [x] CPU tests isolate contexts, detect stale overlays and compare cached/full results
  for parameter, internal-edge, public-interface and shared-resource hazard edits.
- [ ] Vulkan/OpenGL raster and supported Vulkan PT lifecycle/capture checks pass;
  unsupported recipes report capability/asset blockers explicitly.

Record cold startup separately from warm edit latency. Initial engineering goals
for a small, resident, shader-unchanged recipe are engine-side warm CPU validation
p95 under 250 ms and candidate-ready to first accepted trial frame under 2 s.
These are proposed targets, not measured gains. Report end-to-end edit-to-capture
latency too, including MCP transport, history convergence and image readback.
Calibrate against a recorded baseline before making budgets acceptance thresholds.

Use Debug with validation for correctness and rebuilt RelWithDebInfo for latency/
performance acceptance. Match fixture, camera, extent, mode, residency and sample
windows; keep builds/tests/other uncontrolled GPU workloads out of measurement.
Preview and run affected tests/consumer contracts. Full source migration runs its
all-variant parity gate once per relevant revision, not on each local edit; full
repository CTest remains opt-in under the existing validation policy.
