# RG3 — External pipeline declarations

- Status: initial load/validate/lower slice implemented and scoped checks passed;
  complete RG3 migration/exit remains active.
- Authority: [RG3](../../docs/render/render_graph/.plan/RG3.md).
- Evidence: [journal](../journal/2026-11-29-render-graph-rg3.md).

## Objective and boundary

Provide a real GPU-free path from a strict versioned pipeline asset to an
immutable CPU artifact and the existing typed RenderGraph compiler. Native
contracts constrain ports, parameters, capabilities and execution. Repeated
instances have independent callback state. Invalid declarations report source
JSON pointers before any factory runs. Composition never opens files in Render.

This slice establishes RG3.1–RG3.3 and the generic RG3.4 lowering seam. Production
raster/hybrid/PT authority migration must follow parity and fixed-role binding
conversion; it is not certified by a fixture compiler. RG4 owns running-process
activation, trial/rollback and physical preparation. No hot reload is claimed here.

## Ownership and acceptance

- Data owns neutral source/artifact DTOs and strict in-memory decoding; Asset
  owns file access, identity, registered loading and dependency requests.
- Resource normalizes and fingerprints immutable CPU artifacts and dependency
  identity/revision availability; never invent source-content revision evidence.
- Render registers native contracts and lowers explicit versioned connections,
  predicates, resources and exports into the existing builder/executor seams.
- PreparedRenderAssetCatalog retains artifacts from RenderAssetPreparer;
  loaders do not depend on Render or backend objects.
- Validate exact fields, duplicate keys/IDs, bounds, ABI, port kinds/formats,
  parameters, predicates, missing/disabled sources, explicit preserving writes,
  cycles, source maps and deterministic hashes. Cache immutable artifacts;
  parsing/semantic compilation do not run per frame.
- Scoped tests prove real asset loading/preparation, repeated-instance lowering,
  checked execution and graph-native observation. Existing production behavior
  must remain unchanged while migration remains explicitly open.

## Stages

1. Neutral schema and bounded strict parser; source-mapped diagnostics.
2. Asset registration/loader and Resource normalization; prepared catalog handoff.
3. Native pass catalog, typed semantic lowering and per-instance callback binding.
4. Focused tests and documented loadable examples/usage.
5. Follow-up production parity migration and RG4 activation evidence.
