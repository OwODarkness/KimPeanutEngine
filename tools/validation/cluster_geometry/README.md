# Cluster geometry validation fixtures

## Traditional Animals LOD comparison

Offline scripts use NumPy, Pillow, SciPy, scikit-image and Matplotlib; these
are analysis-tool dependencies and add no Runtime dependency.

The static whole-mesh fixture uses 462,736 instantiated triangles, compared
with 462,750 in the GPU 1 px cut. It preserves the source scene hierarchy,
material slots and vertex normals. It does not implement runtime distance LOD.
Use the existing pinned meshoptimizer source without modifying it:

```powershell
cmake -S build/_deps/kp_meshoptimizer-src -B save/validation/cluster_geometry/traditional-lod/meshoptimizer-build -G "Visual Studio 17 2022" -A x64 -DMESHOPT_BUILD_SHARED_LIBS=ON -DMESHOPT_BUILD_DEMO=OFF -DMESHOPT_BUILD_GLTFPACK=OFF -DMESHOPT_INSTALL=OFF
cmake --build save/validation/cluster_geometry/traditional-lod/meshoptimizer-build --config RelWithDebInfo --target meshoptimizer -- /m:1
python tools/validation/cluster_geometry/prepare_traditional_lod.py --library save/validation/cluster_geometry/traditional-lod/meshoptimizer-build/RelWithDebInfo/meshoptimizer.dll
tools/asset-import.bat import model\threedscans_animals\cg4_traditional_lod.gltf
```

Launch `level/cg4_animals_traditional_lod.level` through MCP. Select conventional
`render.geometry.cluster mode=source`; V or `render.geometry.view` selects
Lit/Triangles. Match the existing overview camera and 1920x1080 viewport.
`cg4_compare.py --traditional-lod` samples this fixture only; all its other
sampling arguments and visibility checks still apply. `cg4_quality.py --modes
traditional_lod --output <path>` compares its captures with the original source.
After the named captures exist, run `cg4_comparison_figure.py` for the three-column
figure. [Manifest](traditional_lod_fixture.json) records settings and hashes;
[evidence](../../../.spec/journal/2026-12-06-animals-traditional-lod.md) records
actual native results and measurement limits. Generated meshes/captures remain local.

For the PSNR/SSIM figure, generate its metrics first:

```powershell
python tools/validation/cluster_geometry/cg4_quality.py --modes traditional_lod gpu_1px --output save/validation/cluster_geometry/cg4/animals-lod-psnr-ssim.json
python tools/validation/cluster_geometry/cg4_comparison_figure.py
```

Quality uses the original full-resolution `scene_color` PNG as baseline, without
resizing or alignment. Full-image and common-foreground RGB PSNR/SSIM are both
reported. Foreground is the union of all compared world-normal masks; SSIM is
Gaussian 11x11, sigma 1.5, population covariance, range 255, averaged over RGB.
Foreground SSIM averages the SSIM map at masked valid window centers. The figure
uses these JSON values and saves a separate `*-comparison-psnr-ssim.png`.

CG0 uses `level/threedscans_animals.level` as its primary scene. The isolated
rhino and 256-instance fourth-animal levels use the same downloaded source;
the analytic level is only a topology/cooker fixture. See the [frozen contract](../../../docs/render/cluster_geometry/.plan/CG0-contract.md).

## Prepare and import

Place the supplied Animals files in `asset/model/threedscans_animals/`, then run:

```powershell
python tools/validation/cluster_geometry/prepare_cg0.py
tools/asset-import.bat import model\threedscans_animals\cg0_rhino.gltf
tools/asset-import.bat import model\threedscans_animals\cg0_goat.gltf
tools/asset-import.bat import model\threedscans_animals\cg0_analytic.gltf
```

The preparer verifies the original source hashes, emits deterministic supplemental
glTF sources that reuse the original binary, generates levels/poses, and records
an explicit indexed/geometric-edge oracle. It does not cook clusters or replace
the normal importer. Source blobs, native products and local metadata remain
ignored. `cg0_fixtures.json`, `cg0_topology.json`, and `cg0_hardware.json` are
checked-in specifications; runtime reports/captures are local evidence.

## Runtime operations

Build the selected configuration and launch the visible runtime through MCP
with the manifest's level and `--render-pipeline pipeline/raster.renderpipeline
--disable-ray-tracing`. Verify startup and modes with MCP. Use Debug Vulkan
validation for correctness and Debug OpenGL for the conventional fallback.
Use MCP captures for ordinary snapshots. Do not start a second engine or
compile while taking optimized timing windows.

The native catalog exposes individual stats and transform commands, but no
timed replay/bulk-sample operation. For that missing operation only, disconnect
MCP, then run the bounded sampler on the existing visible process:

```powershell
python tools/validation/cluster_geometry/cg0_runtime.py sample --fixture dense --pid <MCP_PID> --configuration RelWithDebInfo --api vulkan
python tools/validation/cluster_geometry/cg0_runtime.py motion --fixture dense --pid <MCP_PID> --configuration RelWithDebInfo --api vulkan
```

The script never launches/stops the engine. It reuses the R6 JSON-lines client,
verifies PID-owned GLFW on Default, fits an exact 1920x1080 render viewport,
disables temporal/SSAO/fog, pins the fixture camera, checks resident/actual
raster modes, and records three near/far pairs of 300 distinct completed-frame
observations after 120 warm-up frames per pose. CPU and GPU frame identities
are retained; a current CPU sample is not claimed to be the delayed GPU frame.
Native `summary_*` metrics stop after their initial window, so they are not
reused as fresh repeated windows.

Reports live under `save/validation/cluster_geometry/cg0/`; PNG captures stay
under `save/screenshots/validation/`. Motion records requested offsets and actual
application frames; it is a discrete completed-frame replay, not an assertion
of subframe camera interpolation. Snapshot mode is available for manual use of
the same transport fallback when necessary; normal agent snapshots use MCP.

Workspace splits are changed through existing Editor commands to fit 1080p.
The CG0 execution saves `save/editor_layout.json` first, then restores it after
stopping the last measurement process. Do not overwrite another user's backup
on repeated runs. Reconnect MCP after the sampler and restore the user's normal
window/layout for the final visible scene.

## Diagnostics boundary

The V shortcut is owned by SceneEditor, including focus/text capture
and edge-triggered cycling. Render receives only per-frame diagnostic information
(Lit/ClusterID/Triangles/LODLevel); it does not handle keyboard input. CG3 visualizes actual cooker IDs selected by explicit CPU diagnostic cuts.
CG4's GPU selection/raster path consumes the same Render diagnostic enum; V
remains Editor-owned. The Animals baseline is recorded in the CG4 evidence.

## CG1 offline product

`cg1_cook.json` records the original Animals cold cook and verified cache load,
including rejected early admission/publication attempts. The landed command and
cache policy are documented in [usage](../../../docs/render/cluster_geometry/usage.md#offline-cooking-cg1).
Products remain ignored in `save/cluster_geometry/`; logs stay under
`save/validation/cluster_geometry/cg1/`. This is CPU artifact evidence, not a
GPU cut/cluster-raster performance result.

## CG2 compute/indirect fixture

`cg2_runtime.json` records MCP-launched Debug Vulkan and OpenGL runs on Animals.
The Vulkan fixture checks GPU-produced indexed arguments through 96x96 raster
readback, empty dispatch, rejected bindings/producers/ranges, recovery and
serial-based resource retirement. OpenGL reports unsupported and renders the
conventional scene. Scene PNGs are ignored under `save/screenshots/validation/`;
they show the conventional Animals scene, not the tiny offscreen fixture.
See [CG2 evidence](../../../.spec/journal/2026-12-06-render-cg2.md) for corrected
development failures, focused tests and limitations. No performance is claimed.


## CG3 resident CPU reference

`cg3_runtime.json` records immutable native-product identity, resident/scratch
admission, independent flat/BVH diagnostic counts and MCP correctness evidence.
The primary dense fixture is `level/cg3_animals.level`; it and
`level/cg3_analytic.level` require prepared cooked products. Missing ordinary
scene products retain conventional geometry. Native cook and reference/view
commands are documented in [usage](../../../docs/render/cluster_geometry/usage.md#cg3-resident-cpu-reference).
CPU structural/boundary proofs supplement native images; normalized depth PNGs
are not float readbacks. These checks make no production performance claim.
