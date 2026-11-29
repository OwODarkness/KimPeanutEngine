# RG2 — Graph-Native Measurement and Inspection Review

- Date: 2026-11-29.
- Decision: current-consumer implementation and scoped correctness verified;
  final performance evidence is recorded in the task journal. Extended provider
  history and future authoring/reload integration remain open below.
- Baseline: `1ae1571` plus RG2 working changes; unrelated MCP startup work preserved.
- Scope: [plan](../.plan/RG2.md), [contract](../../../../.spec/specs/render-graph-rg2.md),
  [evidence and file manifest](../../../../.spec/journal/2026-11-29-render-graph-rg2.md).

## What is implemented

| Component | Current behavior |
| --- | --- |
| Compiler catalog | All authored instances, stable IDs/type/version/source/tags/conditions, enabled/cull state, ports, dependency witnesses, resource versions/producers/exports/lifetimes and transition intents |
| Generic execution | CPU preparation/transition/attachment/record/teardown and inclusive total; emitted recorder work; failure/reuse/skips; no pass-specific profiling calls |
| GPU observation | Bounded dynamic maps for 256 live scopes, originating CPU frame/generation/actual submission serial; fenced Vulkan retirement and four nonblocking OpenGL slots |
| Retention | Eight pending GPU joins, eight immutable query pins, latest frame for 256 instance/outcome pairs; explicit missing/expired/evicted availability; cycle-free CPU metadata |
| Consumers | Graph-derived summaries, statistics and neutral profiler; categories/totals share catalog data; custom descriptors/value/unit rows are generic |
| Commands | Render-owned snapshot/pass/resource/explain/diff/capabilities; static catalog and MCP scalar arguments; no runtime command-list discovery |

Adding/repeating/reordering/disabling/culling/removing an instance does not require
profiler enums, fixed timing registration, total lists or inspector rows. Old flat
fields are a frozen compatibility projection by stable instance name; native
user_key dispatch ordinals do not determine observation identity. New native
algorithms still need implementations and builds; RG3/RG4 own external composition.

## Ownership and cost

Compiler/executor/collector remain Render owners. Graphics owns query objects,
query-slot retirement and native counters; no Vulkan/OpenGL types enter the
observation schema. Runtime injects its existing atomic published-metrics seam
into a Render-owned adapter. Editor consumes immutable values. The archive owns
CPU records and catalogs, never GPU objects or frame bindings. Archive bases have
no archive pointer, preventing self-retention. Registration tokens release query
state with their owning provider.

Catalog/identity preparation is cached once per immutable plan. Immediate work
checks generation/bounds and counter reset; no per-frame structural scan or new
full-validation worker is added. JSON export is on demand. Query budgets and
availability are explicit; GPU scope sums exclude claims about queue/frame span.
External counts have common_recorder_only coverage. Required rendering safety
checks and existing frame-fence synchronization remain intact.

## Evidence and remaining boundaries

The journal records the 166-case initial affected test set, final 41 focused
regressions, 14 Python catalog tests, Debug Vulkan/OpenGL runs, textured Sponza captures,
PT failure/recovery, pinned queries and one-frame outcome retention. Performance
numbers use rebuilt RelWithDebInfo, matched mode/fixture/camera/viewport/residency,
and a separate sampling interval without builds or tests.

Matched completed 300-frame windows showed CPU p50/p95 of 7.363/9.734 ms before
and 3.221/7.874 ms after. This is no observed regression in the tested scenario,
not an isolated speedup claim. The separate current 100-frame sample measured
5.598/8.304 ms CPU and 0.030/0.041 ms executor observation work. The latter excludes
collector/archive/export cost; see the journal for conditions and sampling limits.

- Buffer/AS allocation-provider history, pool reuse, high-water and retirement
  event timelines are not yet exposed; unavailable fields remain null.
- Source asset/shader revisions, typed external parameters, validation-only source
  results and history-compatibility diffs await RG3/RG4.
- Hardware cache/shader instruction/image-quality metrics are not inferred.
- Draw scheduling, light clusters and executable strategy actions remain RG5–RG7.
- RG1's broader historical R5/Cornell/native transient-buffer gates stay open.
- Desktop scrolling was blocked by the computer-use helper's missing kernel assets;
  visible profiler rendering and native semantic columns were inspected. Shared
  data/schema and generic row logic are covered separately; see the journal.
