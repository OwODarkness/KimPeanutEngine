# RG3 — Initial CPU declaration path checkpoint

- Date: 2026-11-29.
- Baseline: 6d366f7 plus the RG3 working changes; unrelated MCP startup work preserved.
- Decision: initial source/artifact/catalog/lowering slice verified; full RG3 exit open.
- Scope: [plan](../.plan/RG3.md), [contract](../../../../.spec/specs/render-graph-rg3.md),
  [evidence and file manifest](../../../../.spec/journal/2026-11-29-render-graph-rg3.md).

The source path is real: Asset registers .renderpipeline, Resource normalizes CPU
artifacts, RenderAssetPreparer publishes immutable artifacts, and Render lowers
typed native contracts into the existing compiler. No Render file loading or
Asset-to-Render dependency was introduced. Compilation runs no factory/GPU work.
Explicit instantiation retains independent callback state and uses the checked
executor; source pointers and parameter fingerprints feed graph-native inspection.

53 unique affected cases have passing evidence (52 initial plus the corrected
single executor-lifecycle fixture). Debug engine/affected targets and the offline
tool build. The same validator executable accepted one- and two-pass source files
and rejected a bad port with its exact JSON pointer. These are CPU composition
checks, not running-process image/activation acceptance. No performance claim.

## Open gates

- The initial native tone-map catalog entry is validation metadata and explicitly
  cannot instantiate production rendering. Generic factory execution uses test
  native contracts. The current production C++ declaration remains authoritative.
- Full native owner/port/state migration and raster/hybrid/PT/capture/history
  parity are required before changing production authority.
- Buffer/AS writes and general transient-buffer allocation remain consumer-gated.
- Parse/semantic diagnostics carry source fields; some graph-level constraint
  diagnostics still identify a pass/graph rather than a precise authored edge.
- Missing dependency content revisions remain absent; diagnostic FNV keys do not
  certify shader ABI, physical bindings, history compatibility or retirement.
- RG4 must verify source edits in a running process, physical preflight, trial,
  recovery and serial-safe retirement. No live source activation was tested here.
