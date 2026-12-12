# WebGL 2 implementation, 2026-12-12

[Spec](../specs/graphics-webgl2.md) · [Stages](../../docs/graphics/.plan/WebGL2.md)

Started at 9d852f48 with unrelated edits. The initial placement scan reported
the two existing concrete desktop includes in common/render_backend.cpp.
Moved only factory composition to backend/backend_factory.cpp. The browser
branch links Math for explicit vector instantiations. It avoids native SDK
links and the application dependency graph. Render owns the unlit mesh pass
and borrows the existing fullscreen mesh and sampler. The example embeds
its CPU product. It does not load an archive or boot the desktop renderer.

The backend has one outstanding fence, per-program vertex array caching,
CPU uniform staging, target-owned images and invalidation of live slots on
context loss. The consumer rebuilds on device generation changes. Common
readiness and generation queries have defaults for desktop backends.
ES source assembly preserves the version and emits defines. A host
`glslc -E` probe rejected ES 3.00 under SPIR-V rules, so the ES path leaves
macro expansion to the browser compiler. Includes need prior assembly.

## Evidence

- Debug build passed with
  `cmake --build build --config Debug --target GraphicsContractTest RenderPassScheduleTest GraphicsSmoke -- /m:1`.
- Previewed with `ctest --test-dir build -C Debug -N -R`, then ran
  `ctest --test-dir build -C Debug --output-on-failure -R '^(PipelineValidation|GraphicsCapabilities|HandleSystem|PreparedRenderAssetCatalogTest|BufferValidation|GeometryView|RenderTargetValidation)\.'`.
  All 19 selected tests passed. The web cases cover stage and product
  identity, source preparation, restricted formats and catalog acceptance.
- `glslangValidator -l` linked both embedded shader pairs. Node syntax
  checking passed for the page script. MSVC syntax checking used GLES3
  declarations and a local shim for the browser APIs.
- A temporary MSVC adapter in the ignored build tree used the installed
  desktop GL driver, GLFW and glad in place of the browser event loop and
  context. On the Default desktop, NVIDIA OpenGL 4.5 rendered eight frames.
  The four RGB samples (36/187/176, 62/110/234, 255/188/81, 247/97/85)
  and background (10/15/23) matched at 512×512 and again at 640×512 after
  simulated loss and restoration callbacks. No GL errors observed.
  This exercises the recorder and pass, without verifying browser semantics.
- Native Debug GraphicsSmoke failed in Vulkan D5.2 before reaching OpenGL.
  The unchanged fixture in engine/example/graphics/rhi_example.cpp declares
  binding 4 as a uniform and omits 16. asset/shader/deferred_lighting.frag
  requires storage and an emissive sampler there. Validation reported
  layout errors 07990 and 07988 and in-flight destruction errors on failure.
  Preserved prior captures. Left the fixture and shaders unchanged.
- The engine MCP status indicated an existing RelWithDebInfo process.
  Did not replace that session or claim native Editor scene validation.

## Open work

The Emscripten 7.0.5 installer hit Windows access denied moving a bundled
test. The user reported an antivirus detection. After the report, stopped
SDK execution. The archived test's Git blob matched upstream. This does
not establish antivirus remediation or attest the whole SDK. The separate
requested SDK manager checkout has no activated compiler. No Wasm build
or real Chromium/Firefox run was performed. Browser negative tests, actual
loss and retirement stress, and a packaged Asset-driven scene remain open.
The desktop fixture needs a separate contract update before full smoke
acceptance.
