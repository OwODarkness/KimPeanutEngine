# WebGL 2 integration into Graphics

Proposed 2026-12-12 against `9d852f48` · [Graphics design](../graphics_module.md) · [Roadmap](../TODO.md)

**Decision.** Add a WebGL 2 implementation of `RenderBackend` and
`CommandRecorder` under `engine/runtime/graphics/backend/webgl2/`. Use
Emscripten to compile a small C++20 browser application to WebAssembly.
Keep one canvas, one context and one browser main thread initially.

**First milestone (W3).** Serve the example over HTTP. In Chromium and
Firefox, render a rotating indexed mesh with a four-color texture, depth
testing and a per-frame transform. Freeze at known poses for pixel checks.
The example isolates RHI behavior from the editor, native runtime loop,
asset importer and deferred renderer. W4 tests resource safety.
W5 is a separate consumer of that verified subset.

## Why a separate backend

The [desktop backend](../../../engine/runtime/graphics/backend/opengl/opengl_backend.cpp)
loads glad through GLFW and uses direct state access for framebuffers.
Its recorder can issue base-vertex and base-instance draws. Even the
[native smoke fixture](../../../engine/example/graphics/rhi_example.cpp)
creates a GLFW window and exercises a nonzero vertex offset. Sharing these
implementations would spread platform checks across creation, binding,
drawing and presentation.

Reuse the [factory and frame interface](../../../engine/runtime/graphics/backend/common/render_backend.h),
[recorder](../../../engine/runtime/graphics/backend/common/command_recorder.h),
generational handles, geometry views, validation and resource descriptions.
Keep context management, GL names, VAOs, program binding maps, fences and
state caching private to WebGL 2. Extract shared GL code only after both
implementations demonstrate identical behavior.

In [bgfx `src/glcontext_html5.cpp` at 885f53c](https://github.com/bkaradzic/bgfx/blob/885f53c938896cda9623203a9c02569284453794/src/glcontext_html5.cpp),
the HTML5 context owner associates a canvas with a version 2 context,
handles resize and destruction, and leaves implicit presentation to the
browser. Adopt that lifecycle here. A single canvas needs neither a
swapchain collection nor a desktop function loader.

## Implementation order

### W0 — Prove the build boundary

Start with a separate build directory and a proposed `WebGL2Smoke` target
under `engine/example/graphics/`. First link the common factory and validators
and create a version 2 context. A standalone JavaScript triangle would miss
the main integration risk.

- Select a small Emscripten build path before the root enters desktop
  `third_party`, Editor, tools and native tests. In
  [Graphics CMake](../../../engine/runtime/graphics/CMakeLists.txt), add
  `USE_WEBGL2`, default off for native builds, extend the no-backend guard,
  and condition private SDK links as well as source lists. Reject unsupported
  target combinations. Keep existing native defaults.
- Audit the link graph. `Core` transitively includes `Resource` and shaderc,
  `Platform` links Windows samplers, and `Graphics` currently names all
  native SDKs. Select the needed base, math, delegate and data contracts
  and portable implementations. Leave the optional GPU sampler empty.
  Keep native shader cooking on the host. Exclude unused managers only
  after checking their consumers. Do not duplicate the public RHI headers.
- Record a working SDK version. Use the [Emscripten WebGL settings](https://emscripten.org/docs/porting/multimedia_and_graphics/OpenGL-support.html)
  `-sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2` on the final link. Use the
  WebGL-compatible GLES3 subset. No WebGL 1 fallback or desktop emulation.

### Build and browser checks

Use a clean, activated Emscripten SDK and a fresh build directory.
The [implementation journal](../../../.spec/journal/2026-12-12-graphics-webgl2.md)
tracks outstanding toolchain validation.

```powershell
emcmake cmake -S . -B build-web -DUSE_WEBGL2=ON -DUSE_OPENGL=OFF -DUSE_VULKAN=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build-web --target WebGL2Smoke
python -m http.server 8080 --bind 127.0.0.1 --directory build-web/www
```

Open the [example](http://127.0.0.1:8080/) in Chromium and Firefox.
The [validation mode](http://127.0.0.1:8080/?validate) samples four face
colors and the background at the first pose, changes the canvas width
and requests loss and restoration through `WEBGL_lose_context`. A pass
requires the changed width and the same five colors after recovery.
Keep the console open for warnings. This check covers one recovery cycle.
Repeat under resize pressure for W4 and exercise the negative cases below.

**Gate.** A clean build emits HTML, JS and Wasm. Inspect the link inputs
for desktop SDKs and run the page from a local server serving Wasm correctly.
If the real factory fails to link, resolve its first dependency before W1.

### W1 — Select the backend and present a clear

1. Append `GRAPHICS_API_WEBGL2` to [GraphicsAPIType](../../../engine/runtime/core/base/type.h).
   Preserve numeric values. Move only the factory definition and concrete
   includes from [common/render_backend.cpp](../../../engine/runtime/graphics/backend/common/render_backend.cpp)
   to a private Graphics composition file outside `common/`. The placement
   check already flags both desktop includes there. Gate each branch by
   its build definition. Disabled APIs still return null.
2. The example owns the canvas element, size and animation callback. Pass
   a stable canvas selector through the existing opaque `WindowHandle`
   for the duration of initialization. The backend copies it, creates
   and makes current a WebGL 2 context, and owns context teardown. Keep
   Emscripten headers out of common types. With the current void
   `Initialize`, expose a startup diagnostic and withhold the recorder on
   failure. Stop the example before scheduling any draws. Request depth,
   disable antialiasing and verify actual context attributes for W3.
3. Each animation callback applies pending resize in drawing-buffer pixels,
   skips zero extent, calls `BeginFrame`, `BeginPresentation`,
   `EndRenderTarget`, `EndFrame`, then returns to the browser. Use framebuffer
   zero, implicit presentation and a fresh clear. Never depend on preserved
   canvas contents. Register [context event callbacks](https://emscripten.org/docs/api_reference/html5.h.html)
   before drawing and suspend on loss from this stage.

**Gate.** Alternating clears fill the canvas after resize and high-DPI
changes. Missing canvas and denied WebGL 2 startup produce a diagnostic.
Unimplemented calls fail explicitly through invalid handles, false or
`HasRecordingFailure()` for void recording operations.

### W2 — Draw an indexed triangle through the recorder

- Start with embedded, API-tagged `ShaderData::source` fixtures. Require
  `#version 300 es`, explicit precision, vertex locations and a fragment
  output. Extend [ValidatePipelineDesc](../../../engine/runtime/graphics/backend/common/pipeline_validation.cpp)
  to accept only matching WebGL 2 vertex and fragment text for this path.
  Reject geometry stages and empty or mismatched artifacts. Compile and
  link in Graphics, report stage and program logs, and discard partial
  objects on failure.
- Implement immutable vertex and index buffers, `BindGeometry`, triangle
  lists, viewport, scissor and explicit raster state. Key VAOs by vertex
  layout and buffer handles including generations and offsets. Validate
  index alignment and bounds before computing the byte offset from the
  view plus `first_index × sizeof(index)`. Support UInt16 and UInt32.
  Reject nonzero `vertex_offset` or `first_instance` before issuing a draw.

**Gate.** A nonzero first index selects the expected triangle for both
index widths. Wrong API, bad source, out-of-range indices and unsupported
offsets produce diagnostics and no draw. Test winding and scissor with an
asymmetric image.

### W3 — Bind a texture and transform

- Start with one outstanding submission. Issue a fence at submission,
  flush and poll with zero timeout on a later animation callback before
  reusing the frame slot. Advance completed serials only on success. A
  timeout skips the frame and yields again. Treat a wait failure as a
  fault. The [WebGL 2 sync rules](https://registry.khronos.org/webgl/specs/latest/2.0/)
  require returning to the event loop. Never spin on a fence.
- Implement one RGBA8_UNORM 2D texture, sampler, depth test and a std140
  transform block. Use `ResourceBindingSetDesc`. Assign dense binding
  points per resource class in sorted `(set, binding)` order. Define shader
  names from that pair in the fixture and host preprocessing contract.
  Resolve block indices and sampler locations once at link time, assign
  them with `glUniformBlockBinding` and `glUniform1i`, and validate limits.
  Test identical binding numbers in different sets.
- Reuse `MapUniformBuffer` with stable CPU staging and
  `MarkUniformBufferRangeWritten`. Upload dirty ranges before consumption
  via `glBufferSubData`. Validate dynamic offsets against queried alignment,
  buffer size and block size. Cache immutable validation by pipeline and
  resource generation.
- Populate [GraphicsCapabilities](../../../engine/runtime/graphics/backend/common/graphics_capabilities.h)
  from the initialized path. Clamp limits to implemented support. Its
  current `SupportsTextureFormat` default accepts unlisted formats. Give
  the web profile an explicit supported set and check usage at creation.
  Keep storage buffers, compute, indirect draws, bindless, RT, float render
  targets and compressed textures disabled. Reject unsupported descriptors
  before allocation. Leave desktop capability behavior unchanged.

**Gate.** At fixed poses verify expected corner colors, occlusion, transform
changes and background against known pixel regions before yielding the
frame. Check UV orientation, clip depth and color conversion separately.
Require both browsers to pass with no unexpected GL or console errors.

### W4 — Prove offscreen rendering, retirement and recovery

- Render into one single-sample RGBA8_UNORM attachment with optional D24S8
  depth/stencil, then sample its color in a presentation pass. Reuse target
  and pipeline compatibility checks, check framebuffer completeness on
  creation, and reject read/write feedback in the same pass. Rebuild
  extent-dependent objects on resize. Keep attachment lifetime with the
  target and invalidate borrowed handles on release.
- Use W3 submission serials for retirement. Invalidate logical handles
  immediately and defer physical deletion or transient
  reuse through the last referencing serial, including the recording frame.
  Fence any already-issued work on a partially failed frame.
- Stop new submissions and drain across callbacks before synchronous
  `WaitIdle` boundaries or cleanup. Guard against entering those boundaries
  with outstanding work. Keep the existing desktop guarantee. Before W5,
  audit the synchronous shutdown path in `RenderSystem`.
- On loss prevent the default loss behavior to allow restoration, suspend
  recording and abandon invalid GL names and syncs. Advance handle
  generations without resetting slot identities to their original values.
  On restore re-query capabilities, then have the consumer replay retained
  CPU products into new GPU objects. Unregister callbacks before destroying
  their owner. Report a persistent loss without spinning.

**Gate.** Resize repeatedly with work pending, destroy and recreate resources,
then force loss and restoration with [WEBGL_lose_context](https://developer.mozilla.org/en-US/docs/Web/API/WEBGL_lose_context).
Verify stale handles fail, the same image returns and live object counts
stabilize. An unavailable loss test remains open. Record browser, GPU,
context attributes, limits, diagnostics and pixel evidence for each run.

### W5 — Connect a prepared scene

Extend [ShaderProcessor](../../../engine/runtime/core/resource/shader_processor.cpp)
on the host to produce WebGL 2 source with its own API define and artifact
identity. Today only desktop GL selects text preprocessing. Package one
mesh, one unlit material, its ES shader pair and an uncompressed texture.
Asset owns identity and loading. Resource prepares CPU products. Extend
the [prepared catalog](../../../engine/runtime/render/prepared_render_asset_catalog.cpp)
to validate the new API explicitly. Reject desktop GLSL and SPIR-V products.

Use a small Render-owned forward pass over those products. Select it before
[RenderSystem](../../../engine/runtime/render/render_system.cpp) constructs
`DeferredRenderer`. Audit two-way API names, projection conventions, frame
slot reuse and teardown. Keep browser scheduling in application composition.
Defer threading, full scene streaming, editor UI and deferred feature parity.

**Gate.** Render the packaged scene through Render with no fixture-only draw
calls or native filesystem dependencies. Confirm the reported API, resize,
context restoration and rejection of a mismatched package.

## Native regression checks during implementation

Follow the [validation matrix](../../validation_matrix.md) at each affected
stage. Add focused cases to `GraphicsContractTest` for shader identity,
formats, binding limits and draw ranges. Its current source list excludes
the factory, so cover factory availability through a linked smoke consumer.
Build affected Debug targets serially. Preview the selected test names
with `ctest -N` before running them. Run native `GraphicsSmoke` on both
desktop APIs after factory and lifecycle changes. At W5 include affected
catalog and `RenderPassScheduleTest` cases and verify a native scene via
engine MCP with Debug Vulkan validation. Browser acceptance always requires
the browser harness.
