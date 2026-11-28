# RG2 — Graph-Native Measurement, Inspection and Explanation

- Status: proposed.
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

Proposed command names below are design targets, not existing commands:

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

- [ ] An agent can explain pass liveness, order, output provenance and failure
  without inspecting backend state or scraping the Editor console.
- [ ] Plan and frame identity never silently drift across queries.
- [ ] Diagnostic locations identify the editable declaration or native owner.
- [ ] Read-only queries produce no rendering mutation or synchronous GPU wait.
- [ ] Graph additions/removals/repeated instances automatically appear in baseline
  measurements, totals, inspector and exports without profiler code edits.
- [ ] Dynamic query coverage, delayed-result identity and retirement are proven.
- [ ] Custom typed metrics are discoverable without bespoke inspector rows.

Risks: stale timing association, query retirement, counter reset/delta errors,
overlapping scopes, excessive snapshot copies and native identity exposure.
Bound retention/cost and measure observation overhead itself.
