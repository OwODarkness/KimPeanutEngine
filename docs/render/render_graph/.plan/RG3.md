# RG3 — Pipeline Declarations Outside C++

- Status: production migration verified (2026-11-29), with scoped parity, runtime
  and same-executable restart evidence. Modular agent authoring remains open;
  RG4 live activation remains separate.
- Checkpoint: [RG3 review and open exits](../.review/RG3.md).
- Execution: [contract](../../../../.spec/specs/render-graph-rg3.md),
  [journal](../../../../.spec/journal/2026-11-29-render-graph-rg3.md).
- Parent: [overview](../overview.md), [roadmap](../TODO.md).
- Dependencies: RG1 compiler/resource contracts; RG2 source-map/diagnostic schema.
- Publication/lifetime: [RG4](RG4.md).

## Authoring follow-up and implementation order

The production migration established external composition authority. It did not
complete agent ergonomics: selection still uses one required built-in JSON and
supported data edits still need restart. Single authority means one resolved
pipeline per renderer context; it does not require one shared source file.

1. [RG3.5 — scoped modular declarations](RG3.5.md): explicit root selection,
   feature-owned typed fragments, immutable dependency bundles, provenance and
   incremental migration of the current production passes.
2. [RG3.6 — focused agent iteration](RG3.6.md): offline component discovery,
   revision-aware validation reuse, reproducible recipes and a warm CLI/MCP loop.
3. [RG4](RG4.md): renderer-scoped candidate preparation/trial/publication,
   restoration and retirement. Ship safe stateless trials first; history/AS edits
   require their owning services' isolation/compatibility evidence.

Pilot SSAO/TAA ownership and offline checks before extracting all production
components. RG3 authoring acceptance additionally requires a local edit without
rewriting the root, scoped evidence reuse and the RG3.6 workflow. The verified
production migration remains accepted while these new gates are proposed.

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

- [x] External data is the single composition authority after migration.
- [ ] Invalid edits are diagnosed before activation with exact source fields.
- [x] Built-in raster/hybrid/PT/capture behavior retains its accepted contracts (scoped evidence).
- [x] Supported topology/parameter edits demonstrably need no engine C++ compilation (restart).

Risks: opaque native port behavior, dependency cycles in DTO placement, hidden
history rules and schema drift. A general-purpose scripting language, plugin
marketplace and arbitrary runtime native module loading are outside this stage.

## Production migration boundary

`asset/pipeline/production.renderpipeline` is the required built-in scene
pipeline. RenderAssetPreparer loads it through Asset and publishes its Resource
artifact. Missing or invalid source fails preparation/compilation; there is no
embedded C++ topology fallback. Native catalog entries describe algorithm access,
attachment layouts, capabilities and owner capacity, without edges or conditions.
The asset owns predicates, explicit SSA lineage, dependencies and exports.

The frame adapter supplies typed physical import providers and callbacks to the
existing target/history/AS owners. Native legacy semantic arguments are mapped
to each instance's resolved ports; their physical role does not choose the input.
TAA's history input and tone-map HDR input now follow those ports. Presentation
and capture resolve the selected exports. Graph transients use the compiled
descriptions and existing Graphics pool/lease lifetime.

Production owners with frame/history state support one enabled instance per
native type. Capacity violations fail semantic validation. Generic independent
factories still support repeated instances. A new native algorithm or independent
history owner needs C++; reconnecting compatible ports does not.

Source v1 additionally supports `when` on optional inputs/exports, nested fallback
references (depth eight), conditional `depends_on` entries `{pass, when}`, and
buffer/AS output writes. `load="native"` retains native/default attachment
operations and is the required non-attachment write form; it does not promise a
discard override. `load="load"` still requires explicit same-root predecessor
lineage. TAA supports bounded `parameters.history_weight_scale` (0–1, default 1),
multiplying the current Render setting without changing the shader ABI.

Compilation/instantiation is cached per immutable artifact/catalog and selected
frame condition set, on first use. No source parse or full graph compile runs on
an unchanged frame. RG3 activates source edits on restart; transactional in-process
publication and retirement remain RG4.

Offline tools share the production native catalog:

```powershell
build/engine/runtime/render/Debug/KimPeanutPipeline.exe --catalog
build/engine/runtime/render/Debug/KimPeanutPipeline.exe asset/pipeline/production.renderpipeline raster
build/engine/runtime/render/Debug/KimPeanutPipeline.exe asset/pipeline/production.renderpipeline hybrid
build/engine/runtime/render/Debug/KimPeanutPipeline.exe asset/pipeline/production.renderpipeline path-tracing
```

The validator remains GPU-free. Its selected mode supplies capability/feature
inputs for analysis; a valid offline graph does not certify GPU preparation.

## Initial implemented boundary

This section records the historical CPU-only checkpoint. The production boundary
above and current tool usage below supersede its migration limitations.

The loadable fixture is `resouce/pipeline/tone_map_fixture.renderpipeline`.
Its schema differs from the illustrative target above: `parameters.exposure`
is not supported by the current native tone-map contract and is rejected.
No production composition or hot reload is implied by loading this fixture.

Data owns neutral `PipelineDocument`/`PipelineArtifact` contracts and bounded
in-memory decoding. Asset registers append-only `KPAT_RenderPipeline` (value 9),
loads `.renderpipeline` files and requests shader-program/material dependencies.
Resource reuses the parsed immutable source and normalizes dependency/artifact
identity without reparsing; RenderAssetPreparer publishes artifacts through
PreparedRenderAssetCatalog::GetPipeline. Render performs no file access.
Dependency AssetID generations are retained as identities; unavailable content
revisions remain explicitly absent. FNV fingerprints are deterministic diagnostic
keys, not collision-proof compatibility or safety certificates.

NativePipelinePassCatalog declares ABI version, owner, typed ports, access/stage/
attachment requirements, accepted formats/samples/loads, scalar parameter schemas,
required capabilities, observations and optional per-instance factories. One
contract supplies validation and inspectable metadata. CompilePipelineArtifact
lowers into the existing builder, and CompiledPipeline::Instantiate explicitly
creates independent callbacks only after validation. Instantiation reuses prepared
state on repeated calls and publishes all newly created callbacks together.
Callbacks record through the existing checked RenderGraphPassContext/executor.
Catalog construction/registration must finish before concurrent read-only compile.

Current source v1 accepts:

- `schema_version`, `id`, optional `imports`/`resources`/`dependencies`, required
  `passes` and nonempty `exports`; all objects reject unknown/duplicate fields.
- Imports name typed providers; resources describe fixed/frame-relative single-
  color textures (`rgba8_unorm`, `rgba8_srgb`, `rgba16f`) or bounded buffer IR.
- Passes name instance/type/version, named inputs/outputs, typed parameters,
  optional `depends_on` and `when`. Ports inherit native accesses; author-supplied
  usage overrides are rejected. Each output names its resource root.
- References use `$imports.name`, `$resources.name` or `pass.output`.
  Named output references retain explicit SSA versions; forward references are
  resolved without making source order a second execution schedule.
- `load="load"` requires an explicit same-resource `predecessor`; `clear` is
  the other supported texture operation. There is no implicit current-version
  reconnection or claimed discard override unsupported by the executor.
- Inputs/exports can use `{ "source": "pass.output", "fallback": "$imports.x" }`
  for a disabled producer. Predicates use booleans or one of feature/capability/
  not/all/any with at most 64 nodes and depth eight.
- Source is at most one MiB/32 JSON nesting levels, 256 passes/resources/imports,
  64 ports/parameters/exports, 128 dependencies and bounded integer/extent values.
  Current semantic texture preparation accepts sample count one and checks a
  conservative aggregate texture budget. Buffer/AS output execution and general
  transient-buffer allocation remain consumer-gated.

Graph inspection exposes each external instance's source file/JSON pointer and
configuration fingerprint; parameter edits separate observation windows.

## Offline validation tool

```powershell
cmake --build build --config Debug --target KimPeanutPipeline -- /m:1
build/engine/runtime/render/Debug/KimPeanutPipeline.exe --catalog
build/engine/runtime/render/Debug/KimPeanutPipeline.exe resouce/pipeline/tone_map_fixture.renderpipeline
```

The tool invokes Asset/Resource and the same 17 production native contracts
without launching the engine or allocating GPU objects. It outputs structured
JSON diagnostics and graph inspection on stdout, with subsystem logs on stderr.
It returns 0 for valid data, 1 for invalid data and 2 for CLI misuse, and labels
reports `validation_only=true`, `native_catalog="production"`. Factories are
absent in the offline catalog; runtime installs the recording adapters. The
explicit raster/hybrid/path-tracing mode uses the renderer's scene-frame compiler,
including presentation/export requirements (`validation_scope="scene_frame"`).
Without that argument the tool validates a generic typed graph
(`validation_scope="typed_graph"`), which also supports isolated fixtures. The
single-pass fixture now uses `render.raster_tone_map`, its required selection
port, and the `fixture.hdr`/`fixture.gbuffer` analysis providers. The former bare
`render.tone_map` fixture contract remains a unit-test helper, not an extra
runtime-native type exposed by this tool.

## Remaining RG3 exit work

Some graph-level constraint failures still map to a pass rather than an exact
source edge. Dependency content revisions and shader/content ABI provenance need
their owning services; diagnostic fingerprints are not safety certificates.
General transient-buffer allocation remains consumer-gated. RG4 must implement
same-process candidate preparation, coherent publication, rollback and serial-safe
retirement. RG3 source edits currently activate on restart. Broader visual fixture
and performance acceptance belong to their existing stage gates.


## RG3.5 accepted follow-up

[Scoped modular declarations](RG3.5.md) now implement explicit startup roots,
feature interfaces, immutable source bundles and qualified binding provenance.
See [usage](../declarations.md) and [review](../.review/RG3.5.md). Source changes
activate at startup; the remaining warm-loop/publication gates remain open.
