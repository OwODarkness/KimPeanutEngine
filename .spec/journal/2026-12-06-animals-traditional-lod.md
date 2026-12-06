# Animals traditional LOD comparison — 2026-12-06

## Boundary and acceptance

Generate one offline, conventional per-mesh LOD near the GPU 1 px cut's
462,750 instantiated triangles. Preserve Animals nodes/transforms, material
slots and source normals. Capture matched rendered and triangle views and
publish a three-column, two-row comparison. This is a static mesh-LOD fixture,
not a runtime distance-LOD system or cluster-cut replacement.

Inspected the existing AssetTool import/cook entry points, Resource cooker,
`prepare_cg0.py`, prepared model path and conventional renderer. The validation
fixture generator owns this one-purpose source derivation beside the existing
fixture generator; production Asset import/Resource preparation and all Render
owners are reused unchanged. It calls the already-pinned meshoptimizer through
its unmodified shared-library C API. No Runtime dependency, GPU owner, shader,
V-toggle behavior or product schema changes are needed. Source data stays local.
Placement: `save/cg4-traditional-lod-placement-before.txt` (no changed C++ files).

The comparison matches aggregate triangle budget and camera, not a proven
equal image error. Whole-mesh simplification uses normal weights 1/1/1,
locked open borders, no sloppy/permissive fallback and unchanged vertex values.
Actual counts and any inability to reach target are reported. No full geometry
re-audit or new runtime validation is introduced.

## Results

The pinned meshoptimizer a225a5772c29aef9fc8c182791dcaba048817cf9 shared build
passes (RelWithDebInfo). Fixture preparation passes; resulting count is 462,736,
14 triangles (0.003%) below the GPU 1 px cut. Five source meshes retain their
original eight scene occurrences. `traditional_lod_fixture.json` contains
per-mesh counts/settings and exact source/output hashes. Only used vertices are
retained, unchanged; indices receive vertex-cache optimization before remapping.

The initial sandboxed import could not publish immutable hard links (Access is
denied). The same authorized import through native execution succeeds in 0.612 s;
this was an environment limitation, not a source failure. Native product:
`c82e67af77650f9cbfa0e953e44a0373537ae084b626c0fad7ccd4b5da39819b.model`.
Archive changes include this task's import alongside pre-existing user changes;
do not stage the archive database.

Debug Vulkan native PID 8688 reaches Ready; conventional G-buffer records eight
calls / 462,736 triangles, no cluster residency or GPU selection, no graph
failure. Lit and triangle captures pass. No Vulkan VUID errors observed in its
logs (`mcp-engine-20261206T095427.554424Z.*.log`). No engine source changed or
engine rebuild was required; reuse the already-built CG4 Debug executable.

RelWithDebInfo PID 31852 uses the exact earlier CG4 binary, SHA256
`637562A2843DAB9CDA890A61A378AF1E78E73DE85E22D4B1EFCF69F501AA4936`.
Native GLFW30 is visible, foreground and on Default. Same camera as source/GPU:
position (3.8,2.6,3.8), yaw 236.169998, pitch -26.649999, roll 0; viewport
1920x1080. PT, ray-query shadows, TAA, AO and fog are off; raster pipeline,
clay materials and environment match. Camera query after captures matches.
Use `cg4-optimized-animals-traditional_lod-*.png` for the five matched captures.
The composed two-row/three-column PNG is
`save/screenshots/validation/cg4-animals-full-traditional-cluster-comparison.png`.

### Quality check

Same RGB PNG/mask metric as earlier CG4; counts and differences are observations
at one fixed camera, not watertightness or a world-space depth proof.

| Metric against full source | Traditional mesh LOD | GPU 1 px LOD |
| --- | ---: | ---: |
| Instantiated/selected triangles | 462,736 | 462,750 |
| Foreground scene-color MAE / 255 | 1.343674 | 0.985321 |
| Foreground scene-color p99 / 255 | 12 | 8 |
| Foreground normal MAE / 255 | 2.337329 | 1.713348 |
| Foreground depth PNG MAE / 255 | 0.176288 | 0.085176 |
| Eroded source-mask pixels absent | 3 | 0 |
| Silhouette differences beyond 1 px | 1 | 0 |

Traditional source simplification applies one proportional ratio per mesh;
cluster LOD allocates detail spatially by the view. This is one conventional
LOD recipe at equal aggregate count, not an optimal hand-authored or all-LOD
comparison. See `save/validation/cluster_geometry/cg4/animals-traditional-quality.json`.

### Optimized timing check

Existing bounded JSON-lines sampler is used only because MCP has no bulk sample
operation; MCP reconnects for captures. No builds/tests run during sampling.
120 completed warm-up frames, 300 distinct completed-frame samples, resident
textures, Lit mode. `animals-traditional-performance.json` retains identities,
camera, samples and percentiles. Earlier source/GPU measurements are in
`animals-performance.json`, from PID 26804 with the same binary/camera/settings.
These are separate process/windows, with uncontrolled GPU clock state; do not
interpret their small total-GPU difference as a comparative speedup.

| Median / p95 ms | Full source (earlier) | Traditional LOD | GPU 1 px (earlier) |
| --- | ---: | ---: | ---: |
| GPU timed-pass sum | 5.6028 / 5.9776 | 2.5358 / 2.6032 | 2.5870 / 2.8035 |
| G-buffer GPU | 5.1530 / 5.1748 | 0.7961 / 0.8179 | 1.2056 / 1.3086 |
| CPU scene preparation + recording | 0.4257 / 0.5515 | 0.3939 / 0.5717 | 2.4511 / 3.7401 |
| Actual frame | 9.4728 / 10.0532 | 9.5100 / 10.1618 | 9.4967 / 10.1356 |

G-buffer API calls are eight in all modes, total draw calls eleven. GPU LOD has
3,970 nonzero GPU draw commands inside eight indirect bins. Traditional LOD has
no selection pass or cluster scratch. Native local-memory telemetry is
746,901,504 B for the smaller standalone traditional fixture; previous source
and GPU were 1,698,615,296 / 2,138,361,856 B in another process, so memory state
includes different resident/prepared assets. GPU timed-pass sum is not an entire
device frame span. The 53.8% figure in the picture remains explicitly GPU LOD
versus full mesh, not a win over traditional LOD. Actual frame throughput stays
about the same. This camera favors cluster LOD's image fidelity, while this
implementation has higher CPU recording cost.

## Changed files, reuse and validation

Added the scoped fixture generator, fixture manifest, level and figure assembler;
extended existing quality/sampling scripts with an optional conventional mode;
updated the fixture README and this evidence. Generated source meshes/native
products, logs and PNGs remain ignored/local. No Runtime, Render, RHI, shader,
dependency direction or GPU lifetime changes. Existing Asset import and V
diagnostic shaders are reused unchanged.

Commands executed successfully: the two meshoptimizer CMake commands in the
README; `prepare_traditional_lod.py --library .../meshoptimizer.dll`;
`KimPeanutAssetTool.exe import --source model/threedscans_animals/cg4_traditional_lod.gltf
--asset-root asset --archive-root content/.archive` (native retry);
`python -m py_compile` on the three changed scripts; native MCP launch/setup,
stats and PNG capture; `cg4_compare.py --pid 31852 --configuration RelWithDebInfo
--traditional-lod --output save/validation/cluster_geometry/cg4/animals-traditional-performance.json`;
`cg4_quality.py --modes traditional_lod --output
save/validation/cluster_geometry/cg4/animals-traditional-quality.json`.

Validation level 3: native visual fixture change; no C++ behavior changed, so
no CTest or full rebuild is needed. Skipped arbitrary camera paths, runtime LOD
transitions, hand-tuned per-mesh budgets and cross-API runs; user requested a
focused Animals baseline. No blocker remains for the static comparison.

Final review: `git diff --check` passes; the fixture assembler runs and its PNG
was visually inspected. Final placement passes (`save/cg4-traditional-lod-placement-final.txt`).
Both native runs have zero observed VUID/Validation Error messages across stdout
and stderr. The traditional optimized report contains all 300 required samples.

## PSNR / SSIM follow-up

User requests PSNR and SSIM with the full-resolution render as reference. Extend
the existing offline quality owner, reuse its matched PNGs and world-normal
masks, and make the figure consume its JSON results. No new capture, engine
change, benchmark or dependency in Runtime is required. Evaluate scene-color
RGB PNG values without resizing/warping or linearization. Report full-image
metrics and a common foreground union mask across all three images; this avoids
letting the large unchanged background dominate the only reported score.
SSIM uses scikit-image's Gaussian 11x11 sigma 1.5/population-covariance form,
data range 255, per-channel RGB averaging. Foreground SSIM averages the valid
SSIM map at masked window centers, rather than calculating SSIM on a flattened
masked image. Results and figure update follow below.

Both comparisons use the same foreground mask (334,354 pixels). Results:

| Render against full resolution | Full-image PSNR dB | Full-image RGB SSIM | Foreground PSNR dB | Foreground RGB SSIM |
| --- | ---: | ---: | ---: | ---: |
| Traditional LOD | 46.424321 | 0.993857 | 38.499136 | 0.964074 |
| GPU 1 px cluster LOD | 48.988256 | 0.996118 | 41.063072 | 0.977058 |

Higher is better. For this fixed camera/equal aggregate triangle budget, cluster
LOD is 2.563935 dB higher in PSNR and 0.012984 higher in foreground SSIM.
Full resolution against itself has PSNR positive infinity and SSIM 1. Source
PNG code values are display output, not linear HDR radiance. No metrics are
computed from triangle-ID colors or the scaled comparison montage.

Commands pass: `cg4_quality.py --modes traditional_lod gpu_1px --output
save/validation/cluster_geometry/cg4/animals-lod-psnr-ssim.json`,
`cg4_comparison_figure.py`, and `python -m py_compile` for both scripts. The
quality JSON records exact SSIM parameters and mask definition. Per the user's
follow-up, the new `*-comparison-psnr-ssim.png` keeps only two footer lines:
performance relative to full mesh and foreground PSNR/SSIM. Full-image results
stay in the report. Changed files are the existing offline quality/figure
scripts, validation README and this journal; no Runtime/ownership changes.

The final requested presentation uses **Lightweight Nanite** as the right-column
and comparison title, removing the 1 px label from the figure only. The measured
threshold/settings are unchanged. Foreground PSNR/SSIM now appear inside their
corresponding Render Result panels; the source panel identifies the reference
(infinite PSNR, SSIM 1). The footer retains a single performance line explicitly
relative to full resolution. Regeneration and visual inspection pass; all source
captures and calculated metrics are unchanged.
