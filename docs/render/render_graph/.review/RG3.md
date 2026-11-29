# RG3 — External declaration checkpoints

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

## Open gates at the initial checkpoint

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

## Production migration review (2026-11-29)

Baseline: dbf62f4 plus this continuation; unrelated MCP startup changes preserved.
Decision: production authority migration is implemented with scoped acceptance.
The initial checkpoint above is historical; its C++ authority, native migration
and buffer/AS-write gaps are resolved for current consumers.

- The required packaged asset supplies composition, predicates, SSA lineage,
  dependencies and exports. The old authored topology and execution switch are
  removed. Native catalog registration has no graph order or condition rules.
- Asset/Resource load and publish immutable source. Render installs native
  callbacks, typed physical providers and checked per-instance port adapters.
  Existing GPU/history owners retain commit/retirement. Stateful owner capacity,
  required history providers and read-only imports are validated.
- All 1,024 condition variants match the pre-migration native access/selection
  oracle. Source order reversal/reconnection, layout/capacity/provider failures
  and alias violation propagation have focused evidence. 136 affected cases
  have passing evidence after two corrected consumer fixtures/behavior issues;
  the focused consumer rerun passed 24/24. A further transient-export lease case
  and final 24-case lifecycle/TAA rerun passed, covering the public scene view.
- Debug Vulkan Sponza rendered PT, raster, hybrid, fog and diagnostic captures;
  injected PT failure retained its original frame and recovered. Debug OpenGL
  raster/normal captures passed. Completed graph observations succeeded and
  identify the production source/JSON pointers. No VUID/validation-error message
  was found in the captured logs. These are correctness, not performance results.
- A source-only restart added `agent_ssao_probe`, routed lighting through it and
  set TAA history_weight_scale to 0.5. Inspection reported 18 definitions, the
  new pass executing one draw with CPU/work and available GPU timing, and a new
  TAA configuration fingerprint. Executable SHA-256 remained unchanged. The
  packaged 17-pass asset was restored and validated afterwards.
- The GPU-free CLI exposes exactly the 17 production type contracts and accepts
  raster/hybrid/PT modes. Its fixture now uses the production raster-tone-map
  contract. Invalid native output reports `/passes/0/outputs/typo` before factories.

Remaining: precise authored-edge witnesses for every graph-level error, complete
shader/content ABI provenance, general transient-buffer allocation and RG4
transactional in-process publication. Restart activation is proven; live reload,
trial/rollback and retirement of published candidates are not implemented here.
No Release performance acceptance or complete visual fixture matrix is claimed.
See the [journal and manifest](../../../../.spec/journal/2026-11-29-render-graph-rg3.md).
