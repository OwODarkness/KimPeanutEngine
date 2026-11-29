# RG3 — External pipeline declarations

- Status: production authority migration implemented and scoped checks passed;
  precise edge witnesses/content ABI provenance and RG4 activation remain open.
- Authority: [RG3](../../docs/render/render_graph/.plan/RG3.md).
- Evidence: [journal](../journal/2026-11-29-render-graph-rg3.md).

## Objective and boundary

Provide a real GPU-free path from a strict versioned pipeline asset to an
immutable CPU artifact and the existing typed RenderGraph compiler. Native
contracts constrain ports, parameters, capabilities and execution. Repeated
instances have independent callback state. Invalid declarations report source
JSON pointers before any factory runs. Composition never opens files in Render.

The initial slice established RG3.1–RG3.3 and the generic RG3.4 lowering seam.
The production continuation below adds raster/hybrid/PT migration with native
access parity, typed bindings, exports and visible runtime evidence. RG4 owns running-process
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
5. Production parity migration (scoped verification complete); RG4 activation remains separate.

## Production migration authorization (2026-11-29)

Migrate raster, hybrid, PT, histories and diagnostic/presentation passes now.
The packaged asset becomes the only production composition authority; remove
the authored C++ topology. Native contracts retain algorithm, port-layout and
capability requirements. Asset/Resource remain the file/preparation owners.
Acceptance requires all-condition semantic comparison, declared-port execution,
source-only production changes with an unchanged executable, Debug Vulkan
raster/PT/diagnostic checks and scoped consumer tests. RG4 live publication is
separate. Reject unsupported singleton duplication before recording.

Owner search: inspected CompileRenderFramePlan/AuthoredEntries, generic pipeline
lowering, RenderAssetPreparer, native pass history owners and graph bindings.
Extend those owners: native access contracts and frame adapters stay in Render;
source decoding stays Data and startup loading stays Asset/Resource. Reuse the
executor and GPU target/history owners. The frame adapter only supplies physical
providers and native callbacks; it must not reconstruct edges or choose ports.
Cache validated variants on first use rather than compiling every frame.
