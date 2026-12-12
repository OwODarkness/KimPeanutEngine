# 2026-12-12 — Transparent surfaces and underwater lighting

[Scope and plan](../specs/transparent-water.md) · [Render design](../../docs/render/PLANS.md#transparency-and-underwater-lighting)

## Run the fixtures

Launch from the repository root on the normal desktop. Both fixtures
use the default scene camera. For OpenGL use `--graphics-api opengl`.

```powershell
.\build\Debug\KimPeanutEngine.exe --mode scene3d --graphics-api vulkan --startup-level level/transparency.level --render-pipeline pipeline/transparent.renderpipeline
.\build\Debug\KimPeanutEngine.exe --mode scene3d --graphics-api vulkan --startup-level level/underwater.level --render-pipeline pipeline/underwater.renderpipeline
```

The panes reuse the local R7 floor and sphere models. The pool uses the
included unit cube. Both roots require the usual engine shader assets.
Set `predict.parameters.freeze_frame` in the underwater root to 57 before
launch to hold 950 ms. Zero restores animation and is the shipped value.

## Implementation and ownership

- The renderer's opaque path already classifies blended sections.
  SceneDrawListBuilder sorts that list by forward depth with stable ties.
  SceneDrawRecorder reuses object uniforms and section indices.
  MaterialAssetResolver preserves authored RGBA on textured blends.
  TransparentPass uses three culling pipelines and reports
  `transparent_draws`. It loads the lighting attachment in place like
  HeightFogPass. It samples only opaque depth. FrameContext allocates
  frame-local bindings for this view so a resize cannot leave it in the
  persistent material cache.
- The shared raster fragment feeds either tone mapping or the water volume.
  WaterTankPass reuses the Physics clock, two GPU steps, state textures and
  submission gate. The wave variant drives the fluid without the rabbit.
  The optical shader reads the integrated state, lit scene, normals,
  albedo and depth. Camera matrices reconstruct the finite water path.
  A dry camera segment above the surface contributes no shaft scattering.
- The interface and caustic estimates use red, green and blue water indices
  of 1.331, 1.335 and 1.338 from [OpenStax, Table 1.2](https://openstax.org/books/university-physics-volume-3/pages/1-5-dispersion).
  A refracted footprint estimates light concentration. Warped cellular
  highlights approximate the fine web. The fixture uses a local lamp proxy
  and ten samples along the submerged ray for shafts.
- The new native pass IDs are appended. The catalog hash changes. Existing
  graphs retain their conditions and pass IDs. No RHI contract, new
  simulation thread, CPU readback or extra history allocation. Render
  releases pipelines through its existing cleanup path.

## Level 3 checks

Working tree based on `d339852a`, including unrelated local edits.
An MSVC C1902 debug database service error in the sandbox required building
on the host. Sequential Debug builds and focused CTest selection follow.

```powershell
cmake --build build --config Debug --target KimPeanutEngine RenderPipelineTest RenderSystemTest RenderPassScheduleTest -- /m:1
cmake --build build --config Debug --target RenderGraphTest RenderSystemTest -- /m:1
$pattern = '^(SceneDrawListTest|MaterialAssetResolverTest|SceneInstanceRecordingTest|WaterTankPassTest|FrameContextTest|PipelineCompilerTest|RenderGraphCompatibilityTest|RenderSystemLifecycleTest\.(PipelineSelections|WithholdsFailedGraph|CharacterizesFrameCapture))'
ctest --test-dir build -C Debug -N -R $pattern
ctest --test-dir build -C Debug -R $pattern --output-on-failure
```

Both builds passed. All 42 previewed tests passed, including the 4,096
legacy graph condition combinations, the two new graph contracts, mixed
sections with transient depth, textured tint and stable ordering.
The transparent shader pair, both wave variants and the water surfaces
passed `glslangValidator` and `spirv-val` for Vulkan and OpenGL.

`tools/agent/placement.ps1 -Paths $paths -Pattern 'RecordWaterPass|RecordTransparentPass|alpha_blend|RecordTransparentSection|GetSampledDepthTexture|SortAlphaBackToFront|WaterSceneInputs|TransparentPass'`
passed for the scoped changes (18 C++ sources and headers). Reviewed the
ownership and lifetimes above. Scoped `git diff --check`, new-file whitespace,
asset JSON and fixture dependency checks passed.

## Runtime observations

The engine MCP launched Debug instances on the Default desktop. A separate
stdio MCP session kept the existing demo available during the initial runs.
Vulkan used the Khronos validation layer. The two new roots disabled path
tracing and ray-query shadows. All numbers below are for 1275 × 724
scene-color PNGs in `save/screenshots/validation/`. The differences are
absolute RGB channel errors on the 0–255 display scale.

- `trans-pane-v1` and `trans-pane-gl` each recorded two transparent draws.
  The sphere occluded the cyan pane through its center. On the horizontal
  stripe, the overlap at (640, 247) was (150, 156, 168). Inverting the
  output transfer and tone mapping on the neighboring bare stripe, applying
  amber at 0.58 then cyan at 0.52, and re-encoding gave that exact pixel.
  Reversing the order predicted (174, 146, 142). Backend mean error was
  0.045, p99 zero and maximum 122 at individual samples.
- `trans-hold-final-vk` and `trans-hold-final-gl` both reported 36,864 cells,
  valid history and 950 ms. Frames 68 and 83 matched exactly on Vulkan.
  Frames 68 and 92 matched exactly on OpenGL. Across backends the mean
  error was 0.053, p99 one and maximum 37. After restoring animation,
  `trans-final-live` frames 8 and 22 differed at 356,020 pixels.
- For the `trans-hold-neutral-vk` control, kept the same 950 ms state and
  replaced all three refractive indices with 1.335. The caustic network
  remained while the rainbow edges disappeared. The maximum red, green and
  blue changes were 73, 1 and 68 levels respectively. At (842, 414) the
  pixel changed from (229, 182, 173) to (156, 182, 184). Restored the
  shader and animated pipeline and verified both original SHA-256 hashes.
- `trans-rabbit-check` rendered the original water tank through its
  predict, integrate and surface passes. The Sponza startup initially
  exceeded a 125 second wait. The retry reached full texture residency
  with ray-query shadows active and path tracing off. Inspected the GI5
  `trans-sponza-base` image visually. An older 1533 × 857 capture was
  unsuitable for a direct pixel comparison.
- No Vulkan validation errors observed. Logs reported direct OBJ compatibility
  and transient target pool warnings. Sponza also reported an unused vertex
  output at location 7. No timing measurements or full repository test run.

## Limits

Mesh transparency is straight-alpha unlit tint and texture. Sections that
intersect or wrap around one another can sort incorrectly. The underwater
presentation is a separate, bounded Cornell study. It has one depth layer,
approximate light transport and a single-valued water height. It cannot
resolve offscreen refraction, multiple nested glass volumes or spectral
path transport. Backend agreement measures consistency. Physical accuracy
needs a separate reference.
