# Editing a selected render pipeline

The scene3d application selects `asset/pipeline/scene3d.renderpipeline`. Use
`--render-pipeline pipeline/raster.renderpipeline` or
`--render-pipeline pipeline/path_tracing.renderpipeline` to select another root.
Paths are Asset-root-relative. An invalid explicit selection fails startup.
The raster root disables `path_trace`; the PT root requests it and retains its
authored raster fallback while scene/capability facts are not ready. Root requests
cannot invent eligibility. The default root follows Runtime mode facts.

Feature internals live under `asset/pipeline/features/`. Raster wiring lives in
`asset/pipeline/raster/deferred.renderpipeline`; PT/AS wiring lives under
`asset/pipeline/path_tracing/`. Change SSAO internals in its feature file, or TAA's
public parameter default in its feature interface. A caller may override that
parameter on its `taa` component. Those supported edits require no C++ rebuild.
Activation in RG3.5 occurs on startup; running-process publication belongs to RG4.

## Schema v2

Each document has `schema_version: 2`, `kind: "root" | "fragment"`, and a local
`id`. Native `type_version` is independent. V1 remains supported; the frozen
`engine/test/unit/render/fixtures/production_v1.renderpipeline` is a test oracle.

Fragments declare an `interface` with `inputs`, `targets`, `outputs` and optional
`parameters`. Port schemas declare `kind` (`texture`, `buffer`, or
`acceleration_structure`) and optional `optional: true`. Export names and typed
public output names must match. Native contracts additionally validate layouts,
formats, sample counts, access, stages, providers and owner capacity.

Root example, with a sibling fragment:

```json
{
  "schema_version": 2,
  "kind": "root",
  "id": "tone_map_test",
  "imports": {
    "hdr": {"kind": "texture", "provider": "fixture.hdr"},
    "gbuffer": {"kind": "texture", "provider": "fixture.gbuffer"},
    "color": {"kind": "texture", "provider": "frame.scene_color"}
  },
  "components": {
    "tone_map": {
      "asset": "tone_map.renderpipeline",
      "inputs": {"hdr": "$imports.hdr", "selection": "$imports.gbuffer"},
      "targets": {"color": "$imports.color"}
    }
  },
  "exports": {"color": "tone_map.color"}
}
```

The fragment:

```json
{
  "schema_version": 2,
  "kind": "fragment",
  "id": "tone_map",
  "interface": {
    "inputs": {"hdr": {"kind": "texture"}, "selection": {"kind": "texture"}},
    "targets": {"color": {"kind": "texture"}},
    "outputs": {"color": {"kind": "texture"}}
  },
  "passes": [{
    "id": "resolve",
    "type": "render.raster_tone_map",
    "type_version": 1,
    "inputs": {"hdr": "$inputs.hdr", "selection": "$inputs.selection"},
    "outputs": {"color": {"resource": "$targets.color", "load": "native"}}
  }],
  "exports": {"color": "resolve.color"}
}
```

Public scalar parameters declare `type`, optional `default`, and numeric
`minimum`/`maximum`. A native parameter uses `{"parameter":"public_name"}` to
forward one. Unknown forwards, bad defaults, unsupported types and ranges reject.
Forwarding does not expose arbitrary native settings.

Components can bind only public ports. Local pass/resource IDs cannot contain
namespace separators; resolved IDs such as `raster/ssao/ssao_filter` are generated.
Bindings alias explicit SSA versions and roots; they add no GPU uses. A preserving
write still needs its predecessor on the same physical root. Component predicates
gate their leaves. Inputs/exports support explicit fallback chains. Required
consumers must resolve an active branch. A dependency on a public output names
its primary producer; conditional dependencies must guard disabled producers.

Only roots import physical providers or constrain known boolean `features`.
`path_trace` also selects the native scene-preparation request; the compiled fact
still requires Runtime scene readiness.
Fragments use `$inputs.name`, `$targets.name`, private `$resources.name`, and
public child outputs. Capability facts remain Runtime/native authority. Providers
cannot bypass read-only/history rules. Sub-resolution interfaces are not certified
by this stage.

## Source snapshots and validation

Asset captures canonical relative references within the configured source root,
detects cycles and verifies the closure stayed unchanged during capture. Limits
are depth 8, 128 unique documents, 256 expanded native instances, 1 MiB per source
and 8 MiB per closure. Expansion also caps component contexts at 512, including
components without native passes. Every known source has a content revision; unknown shader
revisions remain unknown. `RefreshPipelineSource` creates a new immutable CPU
snapshot without invalidating cached Assets or changing an active bundle. Custom
offline callers may supply its allowed workspace root explicitly.

```powershell
build/engine/runtime/render/Debug/KimPeanutPipeline.exe --catalog
build/engine/runtime/render/Debug/KimPeanutPipeline.exe asset/pipeline/scene3d.renderpipeline raster
build/engine/runtime/render/Debug/KimPeanutPipeline.exe asset/pipeline/scene3d.renderpipeline hybrid
build/engine/runtime/render/Debug/KimPeanutPipeline.exe asset/pipeline/path_tracing.renderpipeline path-tracing
```

These are CPU checks using production contracts. A mode argument also checks the
scene presentation contract. Omit it for an isolated typed graph fixture. Reports
include the source manifest, qualified measurements, leaf pointers, instantiation
chains and binding origins. `render.graph.snapshot` exposes the same provenance
in a live engine, including renderer context and selected source revision.

Each renderer retains its accepted bundle and native state. Composition is reused
across its lazy condition variants. Full graph checks finish before execution;
GPU/history owners retain submission and retirement responsibility. Offline checks
cannot prove visual behavior. The discovery index, affected recipes and warm test
workflow are implemented for CPU candidates in [agent workflow](agent_workflow.md);
the warm GPU trial loop and live activation remain [RG4](.plan/RG4.md).
