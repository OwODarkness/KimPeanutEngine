# Cluster Geometry Usage and Validation

GPU selection controls remain planned. CG1 implements offline cooking; CG3 adds
explicit resident CPU reference modes. The early
triangle shader diagnostic is independent of the future cluster consumer.

Hover the Scene viewport, then press **V** to cycle **Lit → Triangles → Clusters → Lit**.
Clusters is skipped when the backend or prepared products do not support it. Text
entry, modified shortcuts, and repeated key events do not toggle the view.
The viewport shows the current mode and shortcut. Only Editor handles V;
Render receives a diagnostic enum. Triangle colors identify draw-local raster
primitives; they are not cluster colors or stable cooked source-triangle IDs.
Opaque standard PBR scalar/instanced draws are supported when the backend enables
fragment primitive IDs. Other materials retain their conventional pipeline.
Returning to Lit restores requested TAA/AO/fog/path-tracing settings.

The console/command endpoint also controls this view:

```text
render.geometry.view
render.geometry.view mode=triangles
render.geometry.view mode=clusters
render.geometry.view mode=lit
```

The query returns `requested`, latest rendered-frame `effective`, and
`triangles_available` and `clusters_available`. A set request is consumed at the next Render frame;
query again or inspect `stats.geometry_diagnostic_view` (0 Lit, 1 Clusters, 2 Triangles) to
verify the output. Unsupported triangle requests fail without changing the view.

CG5 will register the remaining controls through existing Render-owned schemas.

## Intended controls and observations

Expose settings for disabled/conventional mode, CPU-oracle diagnostic mode,
GPU-cluster mode, error threshold in pixels, strict product admission, and
cluster/LOD/group/error/fallback visualization. Start at a nominal 1 px threshold
and test 0.5/1/2/4 px. Occlusion remains separately disabled until CG7 acceptance.
Report requested and actual mode plus capability/fallback reason; an enabled
setting does not establish that cluster geometry was rendered.

Metrics must include source and selected triangles, candidate/selected clusters,
groups/nodes tested, per-bin capacity/used/zero commands, native multi-draw calls,
CPU preparation/record time, GPU selection/raster time, resident/scratch bytes,
fallback and overflow/rescue counts, product revisions, and submission identity.
Do not compare just native draw-call counts: one multi-draw may contain many
indexed commands. Delayed GPU metrics retain the producing frame identity.

## Offline cooking (CG1)

Build the CPU tool, then cook the existing source explicitly:

```powershell
cmake --build build --config RelWithDebInfo --target KimPeanutAssetTool -- /m:1
.\build\engine\tool\asset\RelWithDebInfo\KimPeanutAssetTool.exe cook-clusters --source model/threedscans_animals/animals.gltf
```

`--asset-root <path>` changes the source root; `--cache-root <path>` changes the
output directory. `--force` reruns cooking and verifies an identical existing
winner. A normal repeat validates and reuses the cached product. The tool prints
its cache key/path, source and product bytes, cluster/group/node counts, levels,
terminal count, cook seconds and peak process working-set bytes on Windows.
`source_geometry_bytes` is the canonical vertex/index/section payload size;
`source_file_bytes` counts package dependency files. Cook time excludes source
decode/fingerprinting; the recorded end-to-end wall time includes them.

The pinned MIT dependency is fetched into the build tree and its license is
copied beside the tool. Nothing under `third_party/` is modified. Cooking uses
strict attribute-aware, index-only simplification with locked boundaries/seams,
nonmanifold fan endpoints and raster-degenerate incident vertices. It preserves
source data and terminal stalls. Invalid ranges/indices/nonfinite data, unsupported
materials and policy overruns fail without publishing a partial hierarchy.
Products stay local/ignored under `save/cluster_geometry/`; no runtime cooking,
GPU cut selection or cluster rendering is enabled by this command.

## Targeted build and test recipe

### CG2 compute/indirect fixture

After launching Debug Vulkan on the Animals level, run
`render.geometry.compute_fixture mode=normal`, then query
`render.geometry.compute_fixture` until `state=passed` and `live_resources=0`.
The expected 96x96 readback contains 2,592 green pixels and no other colored
pixels. `mode=empty` expects black; `fail_binding`, `fail_producer`,
`skip_producer` and `invalid_range` expect `state=rejected`. Query before starting
the next case because resources retire asynchronously. Running `normal` after a
rejected case checks recovery. OpenGL reports `unsupported` without allocating
fixture resources. These are correctness checks, not performance measurements.

The existing relevant targets are `ClusterGeometryTest`, `ResourceUnitTest`, `ModelDecoderTest`,
`GraphicsContractTest`, `RenderGraphTest`, `RenderSystemTest`,
`RenderPassScheduleTest`, `GraphicsSmoke`, and `KimPeanutEngine`. Each stage maps
changed behavior to its affected target/consumer closure. Proposed new test
prefixes are `ClusterCooker`, `ClusterProduct`, `ClusterCut`, `ClusterResidency`,
and `ClusterGeometry`; they do not exist at planning time.

Example future CG4 selection after tests have been added:

```powershell
cmake --build build --config Debug --target GraphicsContractTest RenderGraphTest RenderSystemTest KimPeanutEngine -- /m:1
ctest --test-dir build -C Debug -N -R 'ClusterCut|ClusterGeometry|Indirect|Compute'
ctest --test-dir build -C Debug -R 'ClusterCut|ClusterGeometry|Indirect|Compute' --output-on-failure
```

Inspect the preview's count/names before executing it. Add direct affected
consumers as required; a pattern selecting zero tests is not evidence. No full
CTest or concurrent builds by default. Reconfigure only when required by CMake
wiring changes. Follow [the validation matrix](../../validation_matrix.md).

## Runtime evidence

Use the KimPeanutEngine MCP status/connect/launch, command, stats, polling, and
screenshot tools first. Correctness is Debug Vulkan with validation enabled;
OpenGL verifies conventional fallback. Launch visibly outside the sandbox on
the `Default` desktop. Do not claim foreground focus without checking the GLFW
window. Use the real registered controls/catalog from the runtime when available.

Capture canonical textured `level/sponza.level` `base_color` and `scene_color`
after texture residency settles, plus the stage's dense/seam fixtures. Save
unique PNG paths under `save/screenshots/validation/`, poll pending requests to
terminal results, and preserve other tasks' captures. Diagnostic GPU readback
for CPU/GPU cut-set comparison is permitted in tests, never for normal submission.

Rebuild RelWithDebInfo before measurement. Freeze fixture/camera path, viewport,
pixel threshold, actual geometry mode, actual PT/ray-query/GI/shadow modes,
validation state, warm-up/residency, and frame window. Record commit and working
tree. Use three paired 300-completed-frame windows after at least 120 completed
warm-up frames; no builds/tests run during samples. Attribute selection, raster,
shading, and total costs separately. [CG6](.plan/CG6.md) owns acceptance targets.


## CG3 resident CPU reference

Cook the exact decoded native model revision used by the level (foreign-source
imports have a distinct precision/hash identity):

```powershell
build/engine/tool/asset/RelWithDebInfo/KimPeanutAssetTool.exe cook-clusters --native-product content/.archive/models/<hash>.model --cache-root save/cluster_geometry
```

Ordinary levels fall back when the cache is absent/corrupt. Strict fixtures
`level/cg3_animals.level` and `level/cg3_analytic.level` set
`cluster_geometry_required: true` and fail preparation instead. No runtime cook.
Source render remains the default even when products are prepared.

Through MCP `execute_engine_command`, use `render.geometry.cluster`:

| Arguments | Result |
| --- | --- |
| `{}` | Query resident/retiring/scratch bytes, selected counts and generation |
| `{"mode":"full"}` | Original clusters, conventional PBR G-buffer bindings |
| `{"mode":"flat","threshold":1.0}` | Independent flat CPU cut evaluator |
| `{"mode":"bvh","threshold":1.0}` | Search-BVH CPU cut evaluator |
| `{"mode":"source"}` | Conventional source rendering |
| `{"mode":"full","reload":true}` | Candidate upload; preserve last good on rejection |
| `{"mode":"full","reload":true,"fail_upload":true}` | Inject partial candidate failure |
| `{"mode":"full","resident_mib":0}` | Whole-instance conventional fallback |

Budgets persist across commands; restore `resident_mib:512, scratch_mib:64`
when leaving a low-budget probe. Mutations require `mode`; query again after a
completed frame because returned status can precede applying the new revision.
OpenGL reports unsupported and retains the conventional path. V controls the editor Lit/Triangles/Clusters cycle.

These CPU modes cache cuts by product/view/settings and disable coverage culling
and instancing on the diagnostic G-buffer path. Shadows/RT keep source geometry.
GPU metadata and worst-case safe-slot scratch are resident, but selection,
reset, rescue arguments and indirect bins become GPU consumers in CG4. No
production CPU traversal or speedup claim is implied by this diagnostic.


Cluster colors hash the actual selected cluster index in its cooked product.
Conventional fallback is gray; it receives no fabricated cluster identity.
With source reference mode, cluster view temporarily displays full-detail
clusters. Select a flat/BVH threshold first to inspect that simplified cut.
Cluster shading is a diagnostic PBR alternate with emission colors; it does
not change source materials or claim the CG4 instance-table shader ABI.

## CG4 GPU controls

Use `level/cg3_animals.level` for the dense, prepared-product fixture. Set
`render.geometry.cluster` with `mode="gpu"`; `threshold` is the pixel error
threshold. Normal GPU frames perform no CPU cut or selection readback.
`culling=false` requests an unculled cut; `full_detail=true` selects original
clusters. `compare=true` requests one delayed, frame-tagged comparison against
both CPU oracles. Query the same command without arguments for `gpu_ready`,
`gpu_comparison`, counts and diagnostics. Counts describe that comparison frame.

`render.geometry.view` accepts `lit`, `triangles`, or `clusters`; the editor V
cycle uses the same Render view enum. The GPU path requires compute/indirect
support and nine simultaneous compute storage bindings. It admits canonical bound opaque PBR
materials; unsupported instances keep their conventional geometry.

For bounded failure checks, set `queue_limit=0` or `command_limit=0` together
with `mode="gpu"` and `compare=true`. Finalization must replace the entire
affected instance with its source section draws. Restore each limit to
`4294967295`. `fail_reset=true` checks graph producer rejection; restore it to
`false` before continuing. `mode="source"` leaves GPU selection.
