# Agent pipeline workflow

RG3.6 provides offline discovery and immutable CPU candidates over RG3.5
composition. [RG4 live transactions](activation.md) add isolated GPU trials,
activation and rollback over process-local completed CPU tickets.
`graph_valid` describes a CPU snapshot, never an accepted renderer generation.

## Locate an edit

Build `KimPeanutPipeline` in Debug. The MCP server's `pipeline_describe` tool
starts its CPU-only helper, independently of the engine:

```json
{"component":"raster/taa","root":"raster.renderpipeline","context":"taa-experiment"}
```

The result identifies the owning source, public interface/defaults/ranges,
qualified native leaves, native ports/layout/provider constraints and capacity,
authored instance binding, effective forwarded parameters and their origins,
instantiation chain, known root consumers, discovery coverage and `base_revision`.
It does not claim that the current renderer uses those edited files:
`active_revision` is null and `active_state` is `renderer_not_attached`.

Defaults resolve through the selected instantiation chain. A parent binding can
shadow a fragment default. `impact` reports effective native parameter changes
and `shadowed_or_provenance_only`, conservatively retaining assembled checks.

`pipeline_workflow("index", {"refresh":true})` explicitly refreshes the configured
discovery root (`asset/pipeline` by default). Describe/validation reuse its known
reverse edges instead of rescanning every root. Reused discovery reports
`snapshot_only`; it cannot establish that no new consumer has appeared. Validation
always captures and compiles the selected current closure. Other listed roots
need separate validation; other Asset mounts are not scanned.

## Validate a candidate

Use workspace editing for a source change, or an explicit experiment overlay.
Pass the described revision to `pipeline_validate`:

```json
{
  "context":"taa-experiment",
  "root":"raster.renderpipeline",
  "expected_revision":"<base_revision from describe>",
  "instance_parameters":{"raster/taa":{"history_weight_scale":0.5}},
  "mode":"raster",
  "graphics_api":"vulkan",
  "width":1280,
  "height":720,
  "compare_cold":true
}
```

`source_overlays` instead maps source-root-relative paths to complete JSON text.
Both overlay types remain in generated workspace records; they do not rewrite
shared sources. An experiment rejects a base whose disk closure changed since
describe. For a deliberate disk source edit, omit overlays: the old described
snapshot supplies the comparison base and fresh disk supplies the candidate.
Describe again to advance that base. A context is bound to one canonical root.

Poll `pipeline_status(ticket)`. Local composition/range checks run immediately;
full selected-root compilation, hazards/liveness and output checks run on at most
two background workers. States:

| State | Meaning |
| --- | --- |
| `local_valid_pending_graph` | Source/public composition passed; full CPU result pending |
| `graph_valid` | Required selected-root CPU checks passed; GPU readiness remains false |
| `rejected` | A required check failed; diagnostics identify the source/pointer |
| `superseded` / `discarded` | Terminal request; a late worker cannot replace this state |
| `interrupted` / `stale_certificate` | Historical pending work was lost, or ABI/build no longer matches |

Identical requests coalesce within a context. Exact full-result reuse also works
across contexts. Identity includes exact closure bytes/edges, instance parameters,
static native ABI, compiler schema, build identity, provider descriptions,
features/capabilities, extent and validation scope. Diagnostic FNV keys only index
the cache; exact signature equality is mandatory. SHA-256 identifies candidates.
`cold` bypasses source/full caches; `compare_cold` compares compiler evidence after
removing ephemeral observation counters. A mismatch rejects the result and
invalidates that entry. Preparation and public composition currently rerun;
recording-only structure rebinding is not certified or silently assumed.

Ticket responses contain a compact graph summary with qualified source identities;
cold/full comparison checks every observation page. `compile_ms` describes the
original compiled evidence when reused; `worker_ms` measures the current check.
Failed early compilation reports `checks_not_certified` rather than asserting
that later hazard/export checks passed. Recipe checks also require their native
leaves to be enabled and live in the selected component.

Checks run only on requests, never per frame/draw. The bridge owns no renderer
pointers or GPU handles. Budgets: eight contexts, eight admitted jobs, two active
workers, sixteen retained tickets, 32 full entries/32 MiB of signatures, and
512 source entries/16 MiB of raw bytes. Existing source limits still apply:
128 documents/eight MiB per closure, one MiB per document, depth eight and 256
expanded native instances. Parsed AST/report memory is bounded by those counts
and input limits, separately from raw-byte budgets.

## Focused recipes

`pipeline_workflow("recipes")` lists `ssao-raster`, `taa-history`, `pt-branch`
and `export-lease`. Validate the listed root, mode, extent and default feature
snapshot with `scene_frame` scope before calling `pipeline_test_recipe`.
OpenGL RT requests fail explicitly. Offline capability flags are analysis
assumptions, not queried device support.

Recipes pin the R7 fixture, startup camera, 1280×720 viewport, sixteen warm-up
frames, eight sample frames, probes and required history/lease policy. CPU testing
reports `cpu_valid_gpu_unverified`. In the offline helper, `gpu=true` returns `blocked_rg4_transaction`,
with empty captures and required Asset preflight, owner preparation, history/AS
isolation, capture/retirement leases and restoration. The fixture's assets have
not been certified by that CPU response. No GPU sample, actual mode, submission,
capture, history transition or restoration is fabricated.

The twenty-edit CPU helper test verifies no C++ rebuild or helper restart.
[RG4 live transactions](activation.md) supply process-local GPU trials and
restoration, with twenty warm OpenGL edits recorded in the
[RG4 journal](../../../.spec/journal/2026-11-29-render-graph-rg4.md).
The live wrapper routes `gpu:true` tests to those transactions. It does not
automatically load a recipe fixture, enforce its warm-up/sample schedule or
capture its probes. Automated recipe capture and matched end-to-end latency
acceptance remain open. Existing `render.graph.*` queries continue to inspect
the accepted renderer independently.

## CLI, commands and storage

`KimPeanutPipeline --serve` accepts one JSON request per line and returns one JSON
object per line. Set `op` to `catalog`, `index`, `describe`, `consumers`, `impact`,
`validate`, `status`, `recipes`, `test-recipe` or `discard`. The MCP helper keeps
this process warm and restarts it if the executable revision changes.
`--source-root <directory>` and `--storage-root <directory>` scope the helper.
`--request '<JSON>'` runs one operation; validation waits up to thirty seconds
for its full CPU result. Use `--serve` for retained live tickets. Positional
whole-file validation and `--catalog` remain compatible.

The CPU contract and live activation/rollback are registered as twelve module-owned `render.pipeline.*`
commands, with `render.pipeline.test` mapping to `test-recipe`. Each takes
`request_json`, a JSON object encoded as a string. Native command discovery is
generated into `mcp/command/render.json`. `pipeline_workflow` also exposes every
operation offline; the typed MCP tools cover describe/validate/status/test.

Asset owns persistent `save/render_pipeline/` records: static catalogs keyed by
ABI/build, `index.json`, context base bytes, immutable candidate source payloads,
ticket reports and recipe results. Files are generated and excluded from commits.
Persisted reports are inspectable historical records, not trusted executable
cache entries. Full evidence caching is process-local. CLI builds use the
executable SHA-256; embedded Runtime commands currently report a clearly prefixed
`contract-build:` compiler stamp, not an executable hash or live device epoch.

Render owns semantic overrides, impact and compilation. Resource prepares
immutable CPU artifacts. The focused Runtime workflow coordinates these owners;
its Render command provider receives an execution callback. Python only carries
JSON to the native helper and does not reimplement the compiler.
