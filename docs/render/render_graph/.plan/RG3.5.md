# RG3.5 — Scoped, Modular Pipeline Declarations

- Status: implemented; scoped correctness verified, 2026-11-29.
- Review: [RG3.5](../.review/RG3.5.md).
- Implemented syntax and usage: [declarations](../declarations.md).
- Execution: [journal](../../../../.spec/journal/2026-11-29-render-graph-rg3.5.md).
- Parent: [RG3](RG3.md), [architecture](../PLANS.md), [roadmap](../TODO.md).
- Agent loop: [RG3.6](RG3.6.md). Publication and GPU lifetime: [RG4](RG4.md).
- Contract: [RG3 spec](../../../../.spec/specs/render-graph-rg3.md).
- Investigation: [planning journal](../../../../.spec/journal/2026-11-29-render-graph-authoring-plan.md).

## Problem and acceptance boundary

At a599624, one required BuiltInRenderAsset::FramePipeline names
`asset/pipeline/production.renderpipeline`. Its 17 passes describe raster, PT,
histories, diagnostics and presentation together. Moving composition outside C++
is verified, but agents still read/edit a shared document and restart the engine.

Authority belongs to one resolved pipeline in one renderer context. Small source
documents may contribute to it. This stage supplies explicit selection, typed
composition and source provenance; RG3.6 supplies discovery/validation/testing,
and RG4 supplies safe running-process activation. Splitting files alone does not
complete the agent workflow.

## Ownership and proposed source layout

| Responsibility | Owner / existing seam to extend |
| --- | --- |
| Choose a root and optional workspace override | Application/Runtime composition; launch settings, RenderAssetPreparer inputs |
| Resolve files, identity, dependencies and immutable source revisions | AssetManager, pipeline loader, Asset dependency records |
| Parse bounded source DTOs | Core Data pipeline declaration parser |
| Normalize the loaded source closure and revision manifest | Resource pipeline processor; PreparedRenderAssetCatalog handoff |
| Instantiate typed subgraphs, check contracts, flatten and compile | Render pipeline compiler and native pass catalog |
| Retain active/candidate bindings and native state | Renderer-scoped RG4 owner; existing native history owners |
| Prepare and retire GPU resources | Existing Graphics owners |

Package layout (the implementation also supplies explicit raster/PT root files):

```text
asset/pipeline/
  scene3d.renderpipeline                 # mode selection and presentation
  raster/deferred.renderpipeline        # component boundary connections
  path_tracing/path_tracing.renderpipeline
  features/
    shadows/shadows.renderpipeline
    gbuffer/gbuffer.renderpipeline
    ssao/ssao.renderpipeline
    lighting/lighting.renderpipeline
    height_fog/height_fog.renderpipeline
    temporal_aa/temporal_aa.renderpipeline
    tone_map/tone_map.renderpipeline
    diagnostics/diagnostics.renderpipeline
  fixtures/                             # explicit executable test roots
```

Render feature owners maintain their declarations alongside their native contract
responsibility. Optional engine modules ship declarations in their own Asset
mounts; they do not append their internals to Render's default file. Application
roots own presentation policy and connections across feature boundaries. Small
single-pass features stay in one document; no mandatory file per pass.

## RG3.5.1 — Select a root explicitly

1. Add a pipeline selection value to the Runtime preparation request and pass its
   prepared Asset identity through RenderSystem/DeferredRenderer initialization.
   Render consumes PreparedRenderAssetCatalog::GetPipeline(selected_id).
2. Move the default scene3d selection to application composition. Remove the
   mandatory FramePipeline entry from the universal Render built-in requirements
   once its caller passes an explicit prepared selection. Other built-in shader
   requirements remain unchanged in this step.
3. Add a Runtime-owned startup option such as `--render-pipeline <asset-path>`.
   This is a proposed interface. Asset resolves it; Render opens no files.
4. Track a renderer-context ID, selected root, source revision and override
   provenance. Share immutable definitions while keeping factories, histories,
   physical bindings and active revisions scoped to their native owner.
5. An omitted selection may use the application's declared default. An explicit
   invalid selection fails with its diagnostic; it never silently selects the
   default. Do not add a second C++ composition path.

The first consumer is the existing scene3d renderer and a dedicated test session.
This does not require a general multi-view editor. Later view consumers use the
same scoped selection contract instead of a process-global active pipeline.

## RG3.5.2 — Specify typed fragments, not textual includes

Introduce strict schema v2, retaining explicit v1 compatibility during migration.
Reuse KPAT_RenderPipeline and `.renderpipeline`, with a document kind distinguishing
root pipelines and fragments. Native pass ABI versions remain independent.

A fragment declares:

- Typed public inputs, write-target bindings, produced outputs and parameters.
- Private resources, native pass instances and optional child components.
- Public parameter schemas/defaults and explicit forwarding to supported native
  parameters. Arbitrary properties or executable expressions remain invalid.
- Local predicates and required environment facts; the root supplies actual
  feature/capability facts and any explicitly authored branch fallback.

A root instantiates components by Asset reference and local instance ID, binds
inputs and write targets, supplies supported parameters and chooses exports.
References may cross a component boundary only through its public interface.
Private names remain local. Native contracts continue to determine actual GPU
access, stage, attachment scope, layout, allowed providers and instance capacity.

Specify `$inputs.name` and `$targets.name` as explicit fragment-bound references.
Forward a public scalar with a typed parameter-reference node, for example
`{"parameter":"history_weight_scale"}`; resolve it to a validated native scalar
before creating callbacks. Reject undeclared forwards and incompatible defaults.
Public outputs must resolve in every selected branch or provide an explicit
fallback. This schema is distinct from a free-form template/preprocessor.

Define any missing native extent/alias relationships needed by a proposed
interface before exposing it. Initial SSAO/TAA/PT recipes keep their existing
frame layouts; fragment composition alone does not certify sub-resolution edits.

V2 component binding example:

```json
{
  "components": {
    "taa": {
      "asset": "../features/temporal_aa/temporal_aa.renderpipeline",
      "inputs": {
        "hdr": "lighting.hdr",
        "gbuffer": "geometry.gbuffer",
        "history": "$imports.taa_history"
      },
      "targets": {"history_write": "$imports.taa_output"},
      "parameters": {"history_weight_scale": 0.5}
    }
  },
  "exports": {"scene_color": "tone_map.color"}
}
```

The TAA fragment forwards its inputs to render.temporal_aa, writes to its bound
history_write target and exports the resulting SSA version as color. Its public
history_weight_scale must respect the existing native 0–1 range. The surrounding
root connects taa.color to tone mapping; the excerpt omits those other instances.

An interface binding is an alias, not an extra GPU read/write. Preserving writes
still name the incoming SSA predecessor and the same target root explicitly.
For example, a fog fragment receives the prior HDR version and a writable HDR
target, then exposes its Load write's result. No implicit current-version lookup,
dictionary merge, wildcard connection, arbitrary file include or code execution.

Physical providers such as frame outputs and ping-pong history are bound at the
root/context boundary. A fragment cannot invent a provider or bypass read-only
imports/history ownership. Tests supply explicit fixture providers through the
same typed seam.

## RG3.5.3 — Load immutable dependency closures

1. Extend Asset dependency requests to include referenced pipeline fragments,
   using the existing typed dependency lifecycle. Resolve canonical Asset identity
   relative to the source and configured Asset mounts/workspace roots.
2. Detect reference cycles with the full source/include chain. Reject path escapes,
   wrong document kinds, duplicate bindings and unsupported versions. Preserve
   deterministic dependency ordering and useful authored paths in diagnostics.
3. Add bounded composition limits: initially depth 8, 128 distinct documents,
   256 expanded native instances, and 8 MiB total source per candidate. The implementation also bounds expansion to
   512 component contexts, including components without native passes. Count
   expanded instances separately from unique files so repeated components cannot
   evade the budget. Reject candidates exceeding current graph/executor limits.
4. Publish an immutable bundle: root identity, every document/revision, declared
   interfaces, dependency edges and source maps. Known source content gets a real
   content identity; unavailable shader/content revisions remain unavailable.
5. Add an explicit source refresh/revision path through Asset for candidate
   preparation. A repeated LoadSync of an already cached AssetID is not evidence
   that a changed file has been read. An in-flight bundle must never mix revisions.

Capture an explicit base-closure manifest plus candidate source revisions/overlays.
If resolving from disk, verify that the captured revision set stayed stable while
loading before publishing it. Report active, indexed and edited revisions
separately; validation of a pinned bundle does not claim every workspace file is
current. Unrelated contexts keep their pinned accepted bundles.

Do not concatenate JSON in Render, unregister an active Asset to force refresh,
or mutate a shared PipelineResource document under readers. Resource owns bundle
normalization; Render owns native semantic composition.

## RG3.5.4 — Compose into the existing compiler

1. Resolve component parameters, predicates, public connections and write-target
   aliases into a Render-owned composition IR. Extend the existing lowering seam;
   do not implement a second scheduler/compiler inside a fragment loader.
2. Preserve an identity path such as raster/ssao/filter. Use structured namespace
   identities internally to avoid delimiter/escaping collisions. Local instance
   names may repeat in separate component instances.
3. Carry each leaf's actual source file/JSON pointer, instantiation chain and
   connection/parameter override origin into diagnostics and RG2 inspection.
   Moving a pass out of the root must not make its source appear to be the root.
4. Lower explicit SSA dependencies and shared-resource hazards across boundaries,
   then run existing liveness, ordering, transition and lifetime analysis on the
   assembled graph. Namespace boundaries do not isolate physical storage.
5. Enforce stateful native owner limits across the entire selected renderer
   context, including repeated/nested components. Shared immutable programs do
   not imply shareable TAA/PT history, shadow cache or candidate state.
6. Expose qualified IDs automatically to profiler/MCP. Keep any frozen legacy
   metric aliases as a compatibility projection; ambiguous aliases report
   unavailable instead of selecting an arbitrary instance. They never register
   graph instances or determine execution order.

## RG3.5.5 — Migrate in bounded slices

1. Pilot SSAO and TAA fragments. Demonstrate SSAO internal route edits and the
   existing TAA parameter using only the owning document plus interface queries.
2. Extract shadows, geometry, lighting, fog, diagnostics and tone mapping without
   changing their native algorithms or GPU owners.
3. Introduce distinct raster and PT roots, retaining shared components where their
   semantics agree. Keep PT scene/history/build contracts explicit.
4. Replace the monolithic production root with thin scene3d composition/default
   selection. Retain a versioned v1 compatibility fixture for the verified baseline,
   not an alternative production authority or a second editable pipeline copy.
5. Update CLI examples, dependency/source index and MCP usage together. Native
   command definitions remain in their owning Render/Runtime modules.
   Whitelist the shipped declaration paths in repository/package manifests;
   experiment overlays, generated indexes, captures and caches stay under ignored
   save/build storage instead of entering the source asset set.

## Acceptance and implementation checks

- [x] Two renderer/test selections can use different roots without editing the
  shared packaged default; their native mutable state remains independent.
- [x] An SSAO/TAA internal edit changes only the owning declaration; unrelated
  root/source files remain unchanged. No C++ build is needed for supported edits.
- [x] Unknown ports/parameters, private-name access, cycles, invalid lineage,
  provider misuse and exceeded native capacity reject with source-chain witnesses.
- [x] Repeated stateless components get distinct resolved bindings and observation
  IDs; repeated stateful owners cannot evade their existing capacity checks.
- [x] Modular raster/PT/hybrid/default diagnostic variants preserve the existing
  native use/dependency/export/lifetime semantics across the applicable matrix.
- [x] Adding a fragment instance automatically adds its measurements and provenance.
- [x] A retained active revision is unaffected by another context's candidate or
  workspace override. GPU publication waits for RG4 acceptance.

Map tests to Data parser, Asset loader/dependencies, Resource bundle/preparation,
Render compiler/inspection and the RenderSystem selection consumer. Compare a
modular candidate with the frozen baseline including content, preserving-write,
success and storage-order dependencies; the existing access fingerprints alone
do not cover every edge kind. Preview affected CTest selections. Runtime migration
requires Debug Vulkan/OpenGL images, history and failure evidence. Apply RG3.6's
revision-aware validation policy; do not run the entire matrix on each edit.


## Accepted implementation details

Production roots are `scene3d.renderpipeline`, `raster.renderpipeline` and
`path_tracing.renderpipeline`. Their feature wiring and private passes follow the
layout above. Root requests constrain resolved Runtime facts; the PT root also
requests native scene preparation. The JSON fallback handles loading/unavailable
scenes. Asset source capture adds a 512-context expansion bound alongside the
planned source/native-instance limits. The existing profiler projection caches
its alias catalog; dynamic graph identities remain authoritative.

Source refresh is an Asset CPU API, not a live activation command. Source-only
SSAO/TAA trials use startup activation. RG3.6 indexing/recipes/cache jobs and RG4
publication are not implemented by this stage. See the journal for precise test,
fixture, build, revision and visual evidence and remaining scope limits.
