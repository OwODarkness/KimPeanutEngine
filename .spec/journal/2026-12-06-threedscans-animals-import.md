# Threedscans Animals Import and Visible Baseline

- Status: complete for import/new level/visible conventional rendering.
- Date: 2026-12-06 (Asia/Shanghai).
- Parent: [CG0](../../docs/render/cluster_geometry/.plan/CG0.md).
- Feature spec: [cluster geometry](../specs/render-cluster-geometry.md).
- Baseline revision: `6ed209429de50554ff810a8b3b2f83ca9221eb15`, dirty tree with
  prior cluster planning and unrelated Live2D edits preserved.

## Operation, ownership, and changes

User supplied `D:/Download/threedscans_animals.zip` and authorized import, a new
level, loading and rendering. Inspected the archive, glTF hierarchy/accessors,
existing AssetTool wrapper, Asset native import/preparation, level schema and
PBR material conventions. Reused offline `ModelImportService` and normal
Runtime/Render loading; no loader, renderer, shader, RHI or dependency changed.

Copied `animals.gltf`, `animals.gltf.bin` and provenance README into ignored
`asset/model/threedscans_animals/`. Source files under Downloads were unchanged.
Imported via `tools/asset-import.bat import model\threedscans_animals\animals.gltf`.
The standard wrapper generated a native model and five material records
(identical material bytes deduplicate), no textures. The checkout-local archive
index and content records were updated by the importer, not by custom SQL.

Created [level](../../asset/level/threedscans_animals.level),
[matte material](../../asset/material/cluster_geometry_clay.material), and
[manifest](../../tools/validation/cluster_geometry/animals_fixture.json). The
level uses the imported logical model key, source transforms/layout, four
animal meshes plus four ground instances, a camera, environment lighting and
a directional light. All five imported material slots use the matte override;
no source mesh simplification or tessellation was performed. `.gitignore`
keeps the new material trackable and generated Animals content records local.
Model product: `c61ffcce3ac0fae25e86df2c799f9dc6784452f760f425ab4bf628cb8a0fce3c`.

The supplied source has 7,877,084 unique triangles and 8,267,234 instantiated
triangles. Counts come from glTF indices/hierarchy and agree with live Runtime
stats. It is geometry-heavy fixture evidence, not a Nanite/cluster implementation.

## Commands and runtime evidence

- `cmake --build build --config RelWithDebInfo --target KimPeanutAssetTool KimPeanutEngine -- /m:1` — PASS.
- `cmake --build build --config Debug --target KimPeanutEngine -- /m:1` — PASS;
  builds ran sequentially.
- Initial sandboxed import decoded successfully but failed publishing an
  immutable model product with `Access is denied`. This was an environment
  publication error, not a source decode failure. The same wrapper was retried
  through approved outside-sandbox execution and completed successfully: six
  product publications, 198,462,316 bytes written, no textures. Timing is an
  importer diagnostic, not a cluster-performance acceptance result.
- MCP `launch_engine`, Debug Vulkan, `level/threedscans_animals.level`,
  `--render-pipeline pipeline/raster.renderpipeline`: Ready with all 15 asset
  operations successful. Completed-frame stats: 8,267,234 triangles, no required
  graph failure, PT inactive, ray-query shadows active. Normal Debug validation
  policy retained; captured scene/base color/world normal. Captured launch
  stdout/stderr contain zero `VUID-`, `Validation Error`, `[Error]`, `[Fatal]`
  matches; this is scoped log evidence, not exhaustive fault injection.
- Stopped that MCP-owned runtime and launched rebuilt RelWithDebInfo Vulkan
  with the same level/pipeline plus `--disable-ray-tracing`. Ready with all 15
  asset operations successful. Stats confirm PT false, ray-query shadows false,
  no required graph failure, 8,267,234 triangles, 14 native draw calls and
  1201x685 render viewport. No performance sampling or budget claim was made.
- Win32 enumeration selected PID-owned `GLFW30` windows. Both launches were
  verified visible on `Default`; final RelWithDebInfo PID 25852 was brought to
  foreground and `GetForegroundWindow()` equalled that GLFW window.
- MCP captures: `save/screenshots/validation/2026-12-06-animals-debug-scene.png`,
  `2026-12-06-animals-debug-base-color.png`, `2026-12-06-animals-debug-normal.png`,
  `2026-12-06-animals-raster-scene.png`, and `2026-12-06-animals-raster-window.png`.
  Scene and full-window output were inspected visually. The optimized scene
  capture tool once returned a transport error, but its requested PNG was
  present afterward; a subsequent full-window capture returned terminal success.
- Inline Python validation — PASS: Level/Material JSON, five imported-slot
  overrides, camera/manifest equality, shader/native product existence, source
  count and RT-disabled launch contract. Markdown audit — PASS: 19 affected
  module/spec/journal documents, 120 local links/anchors, no errors.
- `./tools/agent/placement.ps1 -Paths asset/level/threedscans_animals.level,asset/material/cluster_geometry_clay.material,tools/validation/cluster_geometry/animals_fixture.json,docs/render/cluster_geometry,.spec/journal/2026-12-06-threedscans-animals-import.md -Pattern 'ModelImportService|SceneVisibility'` — PASS. Data/documentation edits contain no C++ ownership changes.
- `git -c core.safecrlf=false diff --check -- .gitignore docs/status.md docs/render/cluster_geometry` — PASS; new Markdown and JSON were also checked explicitly. Final scoped status shows the new level/material/manifest plus intended ignore rules and checkout-local archive-index update; generated model/material content records are ignored.

## Limits and remaining work

This task changes fixture data only. CTest and an additional Sponza regression
were not run: no shared rendering/material implementation changed. OpenGL,
camera-motion quality and normal-close retirement stress are unverified here.
The final user-facing runtime is left open in RelWithDebInfo Vulkan raster mode.

CG0 remains open: isolate dense-mesh and many-instance variants, freeze a camera
path, 1080p/quality thresholds and matched baseline windows, and resolve the
remaining ABI/capability/budget gates. Full-model data is local and ignored;
fresh checkouts must reproduce the AssetTool import. Source-use/redistribution
rights have not been established merely by the archive's provenance README.
