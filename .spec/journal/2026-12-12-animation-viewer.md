# Animation viewer · 2026-12-12

[Scope and ownership](../specs/animation-viewer.md) · [Engine host](../../docs/engine/PLANS.md)

## Use

Run the following from the repository root. Builds with the separate launcher
can also select **Animation** there.

```powershell
.\build\RelWithDebInfo\KimPeanutEngine.exe --mode animation-viewer --graphics-api vulkan
```

The included Beacon rig has Wave and Idle clips. Use **Open rig...** or supply
`--animation-model "D:\Models\Hero.glb"`. Select a node in the hierarchy or
pick a joint in the viewport. Drag to orbit, scroll to zoom and drag on the
timeline to seek. The clip menu includes the reference pose. Reimport publishes
a replacement only after its CPU import and GPU upload have succeeded.

## Decisions and files

- At `b614f2e2` with other work in progress, inspected the static Assimp
  decoder and native model path. Kept vertex order and inverse binds together
  in `engine/module/animation/asset`. Existing Assimp, ImageIO and Math
  suffice. A single background import produces an immutable model. The
  session in `viewer_state.*` owns the pose, clock, selection and camera.
- `engine/module/animation/runtime` samples local TRS, composes parent-first
  globals and builds one matrix per node and inverse-bind pair. The preview
  renderer in `render/` owns immutable device buffers and the offscreen
  target. FrameContext owns transient bindings and the skin palette.
  Replacement and shutdown wait for submitted draws to finish. Keeping one
  1536 × 1280 target avoids accumulating cached image descriptors on resize.
  Projection follows the displayed aspect ratio.
- `animation_viewer_host.*` follows the Panel and Live2D owned-window flow,
  using EditorUiHost and the neutral controls in `editor/`. The registration
  and module CMake files link through application composition. The Runtime
  host stays independent of concrete Editor code. Updated `launch_options.*`,
  `engine.cpp` and `runtime_startup.cpp` so standalone hosts report their
  actual name and can enter presentation activation without a level load.
  The pilot had reported Live2D and stopped at presentation ready.
- The launcher entry in `engine/editor/startup/launcher_view.cpp`, its art
  and its selection test belong to the separate, untracked launcher work.
  The standalone mode registers independently. Added `asset/animation/beacon.gltf`,
  `asset/shader/animation_preview.{shader,vert,frag}`, narrow `.gitignore`
  exceptions, usage in both READMEs, the engine plan and status entry.
  Tests live under `engine/test/unit/animation` with launcher and runtime
  coverage in `editor/launcher_view_test.cpp`, `runtime/launch_options_test.cpp`
  and `runtime/runtime_startup_test.cpp`.
- The external FBX pilot showed a skeleton approximately 100 times larger
  than the geometry. Traced the incoming offset to Assimp 5.4.3
  `FBXConverter::ConvertNodes` and `ConvertCluster`. For that version only,
  replace the source parent's local contribution with the global mesh bind.
  Covered the correction with `fixtures/scaled_skin.fbx` and a binary FBX.

## Validation

Level 4, scoped to the new module, launch, startup and editor consumers
because the application target graph and a shared launch header changed.

```powershell
cmake -S . -B build
cmake --build build --config Debug --target AnimationUnitTest KimPeanutEngine RuntimeLaunchOptionsTest EditorLauncherTest -- /m:1
cmake --build build --config Debug --target AnimationUnitTest RuntimeStartupTest AnimationViewer -- /m:1
cmake --build build --config Debug --target KimPeanutEngine -- /m:1
cmake --build build --config RelWithDebInfo --target KimPeanutEngine -- /m:1
```

- Debug succeeded. A shared compilation PDB conflict (C1090) and another
  session holding the executable (LNK1168) cleared on serialized retries.
  While the main file was busy, linked the same Debug target and updated
  libraries with `/p:BuildProjectReferences=false /p:TargetName=AnimationValidation`
  for isolated runtime checks. The normal executable then linked successfully.
- Previewed each selection using `ctest --test-dir build -C Debug -N -R`
  and ran the same filter with `--output-on-failure`. All 55 passed.
  `^Animation(Import|Pose|Viewer|ViewerUI)\.` covered 11,
  `^RuntimeStartupCoordinatorTest\.` covered 8 and
  `^(RuntimeLaunchOptionsTest|LauncherViewTest|LauncherCatalogTest)\.` covered 36.
- Ran `tools/agent/placement.ps1 -Paths` on the touched module, launcher,
  Runtime and tests with a symbol search for host recording, pose evaluation,
  FBX bind correction and launcher parsing. Structural checks passed for 28
  source files. Reviewed ownership and the scoped diff.
- The shared MCP service was busy. Used an isolated instance of the same
  repository MCP server with separate ports. Verified GLFW30 on the Default
  desktop and startup ready for all four checks. Window screenshots are in
  `save/screenshots/validation/animation-verified-{robot,gl,fox,fbx}-{0,1}.png`.
  The 1280 × 800 pairs differed inside the model viewport by 55,481, 46,594,
  41,258 and 3,795 pixels respectively at a maximum channel difference over 10.
  Visually checked Beacon on Debug Vulkan with validation and OpenGL, plus
  Khronos Fox GLB (three clips) and Assimp animation_with_skeleton FBX
  (one clip) on Debug Vulkan. All four closed normally with empty stderr
  and no validation errors in their MCP logs. The external models stayed
  under the ignored build directory.
- The normal RelWithDebInfo build passed. Launched its KimPeanutEngine.exe
  with the documented command via MCP, confirmed ready on Default and saw
  Beacon waving in `animation-release-robot-1.png`. Closed the test window.
- The canonical textured `level/sponza.level` on Debug Vulkan initially
  fell back from world GI to screen GI (reason 3) with ray-query shadows
  active. The requested RTGI profile did not verify. Repeated with the
  explicit raster profile. Both readiness and live verification passed
  with ray tracing off. After residency settled (469,882,996 bytes, zero
  incomplete), captured `animation-raster-scene-base_color.png` at frame
  3170 and `animation-raster-scene-scene_color.png` at 3184. Compared with
  the 1275 × 724 `trans-sponza-base` pair. Textures and geometry were
  present, with mean absolute RGB differences of (2.16, 2.05, 2.13) in
  base color and (13.67, 10.76, 10.90) in scene color on an 8-bit scale.
  The prior lighting profile differs, so this establishes scene usability
  only. No changes were made to GI. No performance run or full CTest.

## Limits

This is a session preview. Skinned geometry and clips stay out of the
static mesh archive and Scene3D. Only embedded clips are playable. There
is no separate clip binding, retargeting, morph animation or editing.
Use linear or stepped tracks and bake cubic splines before export. Skinning
uses the strongest four weights, normalized to UNORM16. Material preview
supports color and a base-color texture. The native file picker and the
suggested anime packs were not exercised in the desktop smoke runs.
