# Cluster Geometry Usage and Validation

Cluster selection/cooking controls below remain planned. The early triangle
shader diagnostic is implemented independently of the future cluster consumer.

Hover the Scene viewport, then press **V** to switch **Lit ↔ Triangles**. Text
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
render.geometry.view mode=lit
```

The query returns `requested`, latest rendered-frame `effective`, and
`triangles_available`. A set request is consumed at the next Render frame;
query again or inspect `stats.geometry_diagnostic_view` (0 Lit, 2 Triangles) to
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

Offline cooking is an explicit Asset/Resource tool operation over existing mesh
decoding. CG1 will document the actual command after tool integration is chosen;
there is no invented `kp.ps1` cook command to run today.

## Targeted build and test recipe

The existing relevant targets are `ResourceUnitTest`, `ModelDecoderTest`,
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
