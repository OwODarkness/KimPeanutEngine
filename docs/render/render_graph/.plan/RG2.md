# RG2 — Graph-Native Measurement, Inspection and Explanation

- Status: implemented current-consumer core; extended provider/authoring gates open (2026-11-29).
- Review: [RG2 evidence and boundaries](../.review/RG2.md).
- Parent: [overview](../overview.md), [roadmap](../TODO.md).
- Dependencies: RG1 retained semantics; read-only schema work can start earlier.

## Requirement clarification — 2026-11-28

Measurement is a core graph capability that automatically follows graph changes.
Adding an ordinary pass instance must not require edits to profiler enums,
fixed arrays, inspector rows, exported totals or a separate measurement registry.
Correcting individual missing rows does not satisfy this requirement.

## Owner and data flow

Render publishes immutable observation values from compiled definitions and
completed frame results. Runtime registers commands through the existing command
registry and render/game-thread handoff. Reuse performance snapshots/capture
services. Editor consumes the same values; it is not the source of truth.
The compiler supplies observation identity/structure, the executor supplies
lifecycle and CPU scope events, and Graphics supplies native emitted-work and
delayed GPU results. One collector assembles immutable measurement records.
Preparation outside the graph remains an explicitly related external scope.

## RG2.0 — Derive measurement from the graph

### Reuse and current limit

RenderGraphExecutor already brackets recording with caller-provided GPU hooks.
Keep this seam, but replace the renderer's enum translation and manual CPU/draw
attribution with graph-derived identities and generic execution scopes. Graphics
already accepts opaque timing IDs; extend query configuration/lifetime instead
of teaching it Render pass types.

Backend configuration currently freezes at initialization and is capped at 64
passes. Snapshots/windows use fixed RenderProfilePass-sized arrays; UI names,
rows and totals use separate lists. See [RG0-F9](../.review/RG0.md#rg0-f9--measurement-hooks-exist-but-observation-is-manually-enumerated).

### Compile an observation catalog

1. Derive records from authored instances and compiled liveness: stable instance
   ID/path, type/version, source location, semantic tags, generation, resource/
   output links and enabled/cull state. Repeated instances stay distinct.
2. Give executable instances generation-scoped tokens. Reconcile stable IDs
   across reload while keeping changed definitions separate in statistics.
   Human labels and fixed enum ordinals are not global observation identities.
3. Generate baseline coverage without pass-authored timing code. External,
   reused, failed and dependency-skipped passes still have lifecycle records;
   absence of GPU work does not remove the graph node from observation.
4. Replace fixed arrays and repeated lists with catalog-indexed records. UI and
   exports enumerate the same catalog; temporary compatibility views derive from it.

### Observe execution and resources

The executor records CPU scopes for transition/prerequisite handling, attachment
setup, callback recording and teardown, plus the overall pass. Define inclusive/
exclusive accounting to avoid double-counting nested scopes. Record preparation
cost and outcome even when failure occurs before the callback or output is reused.

Use a common-recorder observation wrapper or scoped counter deltas to attribute
emitted draw/instance/dispatch/AS-build and binding counts to the active instance.
Handle counter reset, failures and external/nested scopes. Keep admitted/requested
work separate when domain owners supply it. Baseline native-work observation
must not require a profiler-specific AddDrawCount inside each pass.

Join logical descriptions/lifetimes with allocation-provider events for estimated
payload, actual allocation, pool reuse, high-water and retirement observations.
Count shared physical storage once; per-pass references do not imply ownership.

Prepare query storage/mappings for the active plan generation. Retain old mappings
until delayed GPU results resolve. Samples include originating CPU frame,
submission serial, plan generation, pass token and availability, rather than the
current polling frame. Collect asynchronously without forcing GPU waits.

Bound query/memory overhead. If a plan exceeds capacity, report explicit sampling,
unsupported coverage or preparation rejection; never silently omit new instances.
This does not require async compute or unbounded query allocation.

### Extend and aggregate metrics

Timers, native work, outcomes and resource observations follow every graph
instance automatically. Custom metrics such as cluster occupancy or PT sample
count require typed descriptors: ID, unit, scope, aggregation, availability and
producer. Generic consumers discover them without bespoke inspector rows.
The graph cannot infer semantic image quality or hardware cache counters by itself.

One collector derives categories/totals from records and tags. UI/JSON/CLI do not
maintain their own pass sums. Distinguish scope sums, measured queue/frame span,
uncovered work and overlapping scopes. Publish completeness, originating frames,
capture-window identity and sample counts. Unavailable is not zero.

### Prove automatic extension

Add a registered pass instance and a second instance of the same type, then
reorder, disable, cull and remove them. With RG3/RG4, modify declarations only.
Catalog, CPU/GPU scopes, counts, resource links, totals, UI and exports must follow
without profiler/inspector code changes or executable rebuilds. Test delayed
results after reload, capacity exhaustion and failure before recording.
New native algorithms and optional hardware metrics still need real implementations.

## RG2.1 — Define one observation schema

Include schema version, source asset/revision/hash, catalog ABI, canonical plan
hash, graph generation, condition/capability key, shader revisions, parameters,
CPU frame number, submission serial and GPU timing frame/availability.
Distinguish authored IDs stable across reload from runtime graph IDs scoped to
one compiled generation.

Publish passes, typed ports, resource descriptions/versions, dependency reasons,
exports, culling/disabled reasons, transition intent and physical binding summary.
Add owner/source location (asset and JSON pointer; C++ symbol for native code),
required-output policy and declared external retained reads. Native handles and
addresses do not enter the agent schema.

Frame observations add outcome/reuse/blocking reason, emitted work, CPU/GPU cost,
memory and validation failures. Record requested versus effective mode. Delayed
GPU timing remains explicitly associated with its actual submission.

## RG2.2 — Add consistent queries

The six Render-owned commands below are implemented and statically cataloged:

| Command | Result |
| --- | --- |
| `render.graph.snapshot` | Bounded immutable observation and snapshot token |
| `render.graph.pass` / `render.graph.resource` | Details within that token |
| `render.graph.explain` | Why live/culled/ordered/transitioned/failed/reused |
| `render.graph.diff` | Semantic difference between definition/plan revisions |
| `render.graph.capabilities` | Effective catalog, usages, draw and light strategies |

Pin a completed frame and its compiled plan for the whole query sequence.
Expired tokens fail explicitly; never combine a new plan with old detail.
Use bounded retention/pagination and report omitted sections. Polling pending
requests uses existing transport semantics; no new network service is needed.

## RG2.3 — Preserve actionable explanations

Provide machine-readable codes, relevant IDs, source fields, dependency witness
paths and remediation category. Distinguish authoring, capability, preparation,
binding, recording, submission and measurement failure. Do not infer GPU success
from a recorded CPU callback. A missing result is unavailable, not zero cost.

Examples to support: why Fog is excluded from PT, why ToneMap consumes TAA output,
why a shadow was reused, which prerequisite failed, why an old-version read
creates a storage edge, and why instancing or clustered lighting is unavailable.

## RG2.4 — Support authoring and experiment consumers

Expose validation-only definition results from RG3/RG4 with source-map errors.
Preserve separate authored and normalized views. Semantic diffs include changed
outputs, history compatibility, native implementation/shader revisions and
ordering domains, rather than raw JSON formatting differences.
RG5/RG6 attach draw/cluster statistics; RG7 attaches strategy decisions by stable
IDs, without placing optimizer state inside the compiler.

## Validation and exit

Use pure serialization/schema tests and existing command-provider patterns.
Test stable ordering, pinned consistency, token expiry, empty/failed frames,
truncation, source maps and delayed GPU timing. Assert explanations for small
graphs against known edge witnesses, not implementation string snapshots alone.
Runtime-check raster, PT, optional capture and reused-shadow observations using
the real running engine; a headless command harness is insufficient.

- [x] An agent can explain pass liveness, order, output provenance and failure
  without inspecting backend state or scraping the Editor console.
- [x] Plan and frame identity never silently drift across queries.
- [x] Diagnostic locations identify the editable declaration or native owner.
- [x] Read-only queries produce no rendering mutation or synchronous GPU wait.
- [x] Graph additions/removals/repeated instances automatically appear in baseline
  measurements, totals, inspector and exports without profiler code edits.
- [x] Dynamic query coverage, delayed-result identity and native query-slot retirement
  are verified for current consumers; allocation-provider retirement history remains open.
- [x] Custom typed metrics are discoverable without bespoke inspector rows.

Risks: stale timing association, query retirement, counter reset/delta errors,
overlapping scopes, excessive snapshot copies and native identity exposure.
Bound retention/cost and measure observation overhead itself.

## Implemented interface — 2026-11-29

Source: `render_graph_observation*`, `render_graph_inspection*`, generic executor
scopes, RenderSystem's collector, and the Render-owned command provider.
[Task contract](../../../../.spec/specs/render-graph-rg2.md) and
[evidence](../../../../.spec/journal/2026-11-29-render-graph-rg2.md) track acceptance.

Every compiled graph retains all authored instance definitions, including disabled
and unreachable nodes. `RenderGraphPassDesc::observation` optionally supplies an
instance path, type/version, tags, condition expression and up to 32 typed custom
metrics. Otherwise identity derives from the pass name. IDs must be unique;
repeated instances can share a type/name when their explicit instance IDs differ.
Use explicit IDs to preserve identity across label edits. AddPass captures its
native declaration location. Compiler work and fingerprints run once per plan.

Typed execution records CPU preparation, transition, attachment, callback and
teardown costs; the total is inclusive and phases partition that scope. Native
recorder deltas distinguish draws, instances, indices, ray dispatches, AS builds
and bindings. Reuse/failure/skips remain separate outcomes. Custom values use
`context.RecordMetric(id, value)` against declared descriptors; unknown/nonfinite
values produce observation diagnostics. No pass-specific profiler registration
is required. External scopes expose common-recorder work deltas with
`common_recorder_only` coverage: direct native calls outside that recorder are not
claimed as counted. CPU/GPU scopes still bracket the complete external callback.

Graphics allocates bounded query storage for 256 pass scopes. Mappings are local
to the active native frame and retain CPU frame, graph generation and actual
submission serial. Vulkan retires at its existing frame fence; OpenGL retains
four slots and reads only available queries. Neither adds a profiling GPU wait.
The collector retains eight pending CPU frames, joins by the complete identity,
and explicitly expires late results. GPU scope sums are not queue spans or a
measurement of acquisition/presentation/uncovered work. Missing GPU values are
null with a coverage reason, never zero. Changed graph definitions separate
percentile windows; repeated delivery of the same GPU frame is not resampled.

Logical resource versions retain producers, exports, use intervals and transition
intent. Frame-local opaque storage groups deduplicate target footprint totals;
actual allocation bytes come from Graphics when supported. Buffer/AS allocation
provider history, pool reuse, retirement and high-water accounting are explicitly
unavailable in this slice. These require provider events rather than estimates
presented as actual allocation history.

Inspection retains eight immutable tokens and pages at most 64 entries. An
automatic archive retains the latest immutable frame for up to 256 distinct
instance/outcome pairs, including passes that execute for only one frame. Archive
bases never own an archive; published roots reference bases, avoiding ownership
cycles. Overflow evicts the least recently observed pair and reports an eviction
count. This is metadata retention, not GPU-resource retention. `snapshot`
without a token pins the latest available observation; `kind=last_failure` pins
the retained failed frame after recovery. Each reports CPU/GPU completion and
availability. Pass/resource/explain/diff requests require a token; expiration is
an explicit error. Pass/outcome selectors pin the original archived frame/catalog, never attach an
old sample to the current definition. Expired/missing matches fail explicitly.
Native handles/addresses are not serialized. Diff compares
pass/resource definitions and reports scope-sum deltas; shader/source-asset
revision and history-compatibility diffs await RG3/RG4.

```text
render.graph.capabilities
render.graph.snapshot --limit 32
render.graph.pass --token <snapshot_token> --id g_buffer
render.graph.resource --token <snapshot_token> --limit 64
render.graph.explain --token <snapshot_token> --id directional_shadow
render.graph.snapshot --kind last_failure
render.graph.snapshot --pass_id capture_view --outcome executed
render.graph.diff --token <before_token> --other_token <after_token>
```

MCP uses `search_engine_commands(query="render.graph")`,
`describe_catalog_command`, then `execute_engine_command` with scalar arguments.
The response is `data.graph`; no runtime command-list discovery is needed. The
neutral profiler enumerates the same catalog, and JSON serialization occurs on
copy/query, not every UI frame. Existing flat-stat enums remain a derived legacy
projection, not the registration authority. External composition/no-build edits,
draw scheduling, clustered lighting and strategy actions remain RG3–RG7 work.
