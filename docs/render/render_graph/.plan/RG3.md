# RG3 — Pipeline Declarations Outside C++

- Status: proposed; schema and examples are design targets, not loadable features.
- Parent: [overview](../overview.md), [roadmap](../TODO.md).
- Dependencies: RG1 compiler/resource contracts; RG2 source-map/diagnostic schema.
- Publication/lifetime: [RG4](RG4.md).

## Decision and edit boundary

Use a strict versioned JSON document initially. It selects registered pass types,
connects typed ports, describes resources, chooses declared conditions and sets
validated parameters. This supports no-C++-rebuild composition without embedding
an interpreter or arbitrary native commands. See the pinned
[Falcor comparison](../references.md).

| Agent edit | Required processing |
| --- | --- |
| Reconnect existing compatible ports, choose outputs or enable a supported feature | Parse, semantic compile and RG4 activation; no C++ build |
| Change supported exposure, batch policy or cluster-grid parameter | Validate typed schema and publish parameters; resource/shader work if required |
| Change supported target size/format | Validate compatibility, prepare resources/pipelines and retire old state |
| Edit a shader used by a registered pass | Asset/Resource shader compilation, interface validation and GPU pipeline publication; no C++ build if ABI supported |
| Add a native algorithm, new port semantics or new RHI operation | C++ implementation and registered contract; composition alone cannot supply it |

## RG3.1 — Define source/artifact ownership

1. Add a pipeline source asset through the existing AssetTypeRegistry and loader
   lifecycle. Asset owns paths, identity, dependency tracking, decoding and errors.
2. Place source/artifact DTOs in an existing neutral Data/Resource contract that
   Asset can depend on without an Asset-to-Render cycle. No Render owner or GPU
   handle enters the loader. Resource processing normalizes CPU data/source maps.
3. Extend the prepared CPU catalog to publish immutable pipeline artifacts with
   dependency revisions. Render consumes prepared values and performs semantic
   validation using its pass catalog; Render does not read arbitrary files.
4. Reference shader/material dependencies by Asset identities. Treat a source
   path as diagnostic provenance, not a physical GPU binding name.

## RG3.2 — Register native pass contracts

Each pass type has a stable namespaced ID, ABI version, owner, typed input/output
ports, parameter schema, supported capability/fallback rules, allowed pass kinds,
attachment/external-read contracts and preparation/recording callbacks. Reflect
or generate inspectable metadata from the same contract used for validation.
Support multiple instances of one type with distinct instance IDs and state.

Reuse existing pass owners. Replace the closed FixedRenderPassId execution
switch incrementally with catalog resolution; retain IDs as compatibility/timing
identities only where needed. Do not put a second execution order in the catalog.
Port contracts constrain accepted accesses; a declaration cannot understate what
the implementation requires. Bind ports through typed resolved handles rather
than automatic string-to-descriptor matching.

## RG3.3 — Specify the first schema

Required concepts: schema version, pipeline ID, asset revisions, imports/providers,
resources/descriptions, pass instance/type/version, typed parameters, named port
connections, explicit preserving-write lineage, outputs and bounded predicates.
Use exact field validation, numeric bounds and deterministic normalization.
Unknown fields/types/ports and duplicate IDs fail with JSON-pointer locations.

Named output ports identify produced versions. Preserving writes explicitly name
their predecessor; fluent current-version behavior must not silently reinterpret
external author intent. Names are authored identities resolved into typed handles,
not runtime physical-resource lookup rules.

Illustrative single-pass fixture document (requires future registered providers):

```json
{
  "schema_version": 1,
  "id": "fixture_tone_map",
  "imports": {
    "hdr": {"kind": "texture", "provider": "fixture.hdr"},
    "color": {"kind": "texture", "provider": "frame.scene_color"}
  },
  "passes": [{
    "id": "tone_map",
    "type": "render.tone_map",
    "type_version": 1,
    "inputs": {"hdr": "$imports.hdr"},
    "outputs": {"color": {"resource": "$imports.color", "load": "clear"}},
    "parameters": {"exposure": 1.0}
  }],
  "exports": {"scene_color": "tone_map.color"}
}
```

This is a schema illustration, not a proposed replacement for the complete
production raster declaration. Production includes selection, diagnostics,
history and external presentation contracts as applicable.

Predicates select features/capabilities from a bounded typed vocabulary. Resolve
them before graph compilation; no mid-frame condition mutation or arbitrary
script execution. Validate branch outputs and explicit fallbacks. Bound expression
evaluation and extent/size arithmetic; reject invalid or overflowing descriptions.

## RG3.4 — Lower and migrate one authority

1. Lower normalized documents and catalog contracts into the existing graph
   builder/IR. Preserve source locations and constraint provenance.
2. Compile a declaration equivalent to the current raster pipeline and compare
   semantic edges, resources, conditions and outputs for all reachable variants.
3. Migrate optional capture/debug outputs and temporal histories, then hybrid
   AS/RT and PT consumers. Capability fallback is authored and observable.
4. Keep C++ and external authoring together only for a bounded parity transition.
   Once accepted, packaged default data is authoritative; remove duplicate
   production composition and fixed resource-role/condition assumptions.
5. Cache by canonical source, catalog/shader ABI, effective conditions and
   resource compatibility. Measure eager variant cost before selecting lazy or
   canonicalized specialization; irrelevant flags must not multiply identical plans.

## Validation and exit

Add parser/normalizer tests in Asset/Resource and semantic tests in Render.
Cover unknown IDs, field errors, cycles, invalid branches, stale references,
port format/sample mismatch, prohibited access, missing imports, changed ABI,
size overflow and deterministic plan hashes. Preview targeted test selections.

Runtime validation through RG4 edits existing pass parameters, enables/disables
an effect and reconnects a legal compatible route in one running process.
Record executable identity unchanged, definition revision advanced, expected
plan/outputs changed and image checks passed. No C++ rebuild between edits.

- [ ] External data is the single composition authority after migration.
- [ ] Invalid edits are diagnosed before activation with exact source fields.
- [ ] Built-in raster/hybrid/PT/capture behavior retains its accepted contracts.
- [ ] Supported topology/parameter edits demonstrably need no C++ compilation.

Risks: opaque native port behavior, dependency cycles in DTO placement, hidden
history rules and schema drift. A general-purpose scripting language, plugin
marketplace and arbitrary runtime native module loading are outside this stage.
