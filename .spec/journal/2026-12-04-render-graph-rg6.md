# RG6 execution — 2026-12-04

Baseline: 7c50604 (RG5); unrelated Live2D changes remain in the working tree.
User authorized the planned RG6 CPU assignment and shader-consumption implementation.
Current shader has a 64-light uniform clamp; common storage descriptors exist as
an enum but common ResourceBinding and general BufferRole lack a storage path.
The scoped design and acceptance are in [the spec](../specs/render-graph-rg6.md).
Validation is pending; this entry does not claim implementation acceptance.

## Implementation and initial checks

Added common read-only storage bindings/BufferRole::Storage through existing
Vulkan buffer/descriptor owners and OpenGL descriptor bindings. FrameContext
retains slot-local upload buffers and reuses them only after its fence-safe Begin.
The Render/light builder owns conservative view-cell AABBs, local sphere admission,
global directional indices, bounded lists, overflow fallback, exact-input cache,
and the version-2 1,024-light storage payload. Deferred lighting retains this
CPU-uploaded buffer as an explicit native external read (no compute dependency).
The unjittered camera partitions the world; jittered world reconstruction feeds
that lookup, and pixels outside the domain use brute force.

Initial 42-case selection passed 38 and failed four new boundary tests. The tests
had omitted homogeneous normalization after view inversion. Investigation also
proved an existing Matrix4::Determinant row expansion used three incorrect minors:
a rigid camera view reported determinant -4.3886 rather than 1. The existing Math
owner was corrected (three cofactor terms), with a nonsymmetric view/projection
inverse regression. Cluster inversion reuses this operation, not a local inverse.
After normalization, candidate-set assertions passed; two test coverage-count
assertions required a denser deterministic sample grid. These are not yet final
passing evidence; the revised build/tests are pending.

## First live correctness evidence

48 selected tests passed (6 Math, 41 Render, 1 new Graphics contract). Debug
Vulkan many-light captures match brute force exactly for base_color/scene_color.
Forcing max_lights_per_cluster=0 reports 396 overflowing clusters and still
matches the brute-force scene image exactly. Debug OpenGL base_color matches
exactly; scene_color differs by one channel unit at one pixel (mean 3.04e-7).
These are scoped captures, not a numeric performance claim. Both GLFW30 windows
were verified on Default via the external read-only Win32 probe. No observed
VUID/error appears in the captured Vulkan process log. Runtime confirms actual
PT=false/ray-query-shadows=false and 257 admitted lights without omissions.

Final comparator gate (before final captures/performance): base_color exact;
scene_color maximum channel error <=1/255 and mean channel error <=0.01/255
for same-API paired deterministic raster captures with TAA off. Freeze residency,
fixture camera, viewport and rendering settings. Performance uses rebuilt
RelWithDebInfo, at least three paired windows, >=180 warm frames per mode, 12
latest-frame samples per window, and reports medians/p95 without uncapped FPS
claims. Record static exact-input reuse separately from moving/rebuild costs.
Final allocation-failure and checked-storage-access tests are still building.

## Additional contract corrections

The 80-case Render/Math selection passed 79; the new storage graph test failed
before recording because its no-read case bound a culled import. A second declared
reader now keeps the import live, so the test actually checks per-pass access.
The 32 Graphics cases passed 31: inserting capability fields at the front changed
existing aggregate initialization. New fields were moved after all existing
fields to preserve that source contract. Revised checks are pending. The native
allocation-failure test passes for invalid handles and throwing allocations,
retaining exactly the same 32-light records in the brute-force payload.

## Accepted contracts and final Debug Sponza

Final selected regressions: 101 Math/Render/graph/activation cases, 32 Graphics
cases, and 14 CPU workflow cases pass (147 unique). Previews and detailed output:
build/rg6-accepted-preview.log, rg6-accepted-tests.log, rg6-accepted-graphics.log,
rg6-workflow-preview.log and rg6-workflow-tests.log. The fresh offline helper
also describes all five public raster/lighting controls successfully.

Final Debug EXE SHA256 CF02FC7244110F4EF1D80B86FF2C5419F512092456E023EA404726941B2AD39C.
Visible GLFW30/Default and loaded VkLayer_khronos_validation.dll were verified
externally for PID 3168. Textured Sponza completed hybrid ray-query shadow frames
and explicit ray_pipeline PT (1 spp, 8 continuation bounces), resident textures,
no required graph failure and no observed VUID/error in the captured process log.
window.resize changed viewport 1201x685 -> 998x554 -> 1201x685 with no required
failure; normal close is not established by MCP stop. Captures use the prefix
save/screenshots/validation/rg6-final-debug-vulkan-sponza-.

Final RelWithDebInfo EXE SHA256
1943A6542FB0C8693EE83F38C9A04958F4F3CE02B12A199F1F7A80635E899D3A.
Both Engine and offline Pipeline helper targets built. The existing LNK4098
MSVCRTD conflict warning is also present in prior RG5 optimized build logs;
it is retained as a build limitation, not a new source error. All build/test work
has finished before the upcoming matched performance sample windows.

## User correction: validate lighting inside the environment

The user correctly pointed out that an isolated tile wall does not demonstrate
local lights in the actual environment. Added level/rg6_sponza_lights.level:
all seven original Sponza objects (geometry, material references, camera, three
lights) and the environment are preserved exactly; 256 new unshadowed local
sources are appended (192 point, 64 spot). Positions span X -12..12, Z +/-1.2
and +/-3.6, heights 0.75/2.3/4.3/6.3; finite range 2.3. Colored groups are arranged
through the hall and galleries. The wall is supplemental only. Actual Sponza
with 259 total admitted lights is now the primary visual/performance workload.
No C++/shader revision or executable changed for this level-data addition.

## Preliminary optimized pair exposed CPU preparation cost

RelWithDebInfo Sponza-259, 1201x685, fixed camera, resident textures, TAA off,
actual PT/ray-query off: first 12-snapshot warm windows reported lighting GPU
p50 2.2784 ms brute force vs 0.820224 ms clustered; frame p50 14.8929 vs 12.9658 ms.
These are preliminary, not final acceptance. Candidate first-record metrics
exposed 26.2602 ms cold CPU assignment, unsuitable for camera/light changes.
Sampling was stopped before editing/building. The builder now unprojects shared
grid corners once, computes each depth boundary once, and rejects disjoint depth
intervals before full sphere/AABB distance. Ownership and ABI are unchanged.
Final scoped tests, image parity and rebuilt optimized pairs must be rerun.

## Depth-slice prefilter and pacing attribution

The shared-corner/depth optimization reduced the first-record assignment metric
from 26.2602 to 8.1172 ms, still above the intended per-frame rebuild cost. The
warmed GPU improvement remained (2.382848 -> 0.81408 ms in the next pair), while
total frame time varied with pacing. Raw snapshot medians showed render_work_ms
6.2799 -> 4.9771, but frame_pacing_ms 7.3145 -> 7.7577 and game_tick_pacing_ms
13.1447 -> 14.5345; no total-FPS speedup is accepted from that pair.

Sampling stopped before the next edit/build. Added conservative per-depth-slice
light candidates (with numeric margin), then retained the same full sphere/AABB
intersection for each cell. This avoids testing all 259 lights for every cell.
The 11 affected cases pass again. Source/ABI/ownership outside this private CPU
algorithm is unchanged. Remaining earlier contract evidence stays applicable.
Final paired performance is still pending, not inferred from preliminary runs.

The final depth prefilter passes all 11 affected cases. A fresh Debug Vulkan
Sponza-259 capture is pixel-identical to the retained same-condition brute-force
reference. Hybrid ray-query shadows were then enabled with clustering active and
all 259 lights admitted: accepted frames, resident textures, no required graph
failure, no observed VUID/error. GLFW30 was verified on Default with the Vulkan
validation DLL loaded (PID 18516). OpenGL final-filter check and the final
optimized paired measurements follow; no performance acceptance is inferred
from Debug timings or the earlier preliminary binaries.

## Sample validity correction

Accepted pair 0 contains 12 distinct advancing completed frames in each mode.
The next control window returned frame 32976 repeatedly for all 12 calls; it is
invalid and excluded, regardless of its numeric timings. The process remained
responsive on Default with no queued transaction. Sampling now rejects any
non-advancing completed-frame snapshot. Restarted the same optimized executable
and fixture for the remaining paired windows; source/settings stay unchanged.

## Accepted outcome and matched no-Debug comparison

The final CPU slice is implemented and scoped verification is complete. The user
then requested journal recording and a focused commit. Final accepted binaries:

- Debug SHA256 F75B6544030B6493CC44405F78360577D5DF6DE573DC4CB8F826F91A4C50E2DA.
- RelWithDebInfo SHA256 9513EE8D824CB6C2F184083695B027FFD97C24CF19B9DF57AC3AEEAB9F35D042.

All performance rows below use the same optimized EXE, Vulkan, normal NDEBUG
validation policy (validation DLL absent), RTX 4070 Laptop/driver 617.42,
level/rg6_sponza_lights.level, all 259 lights, authored camera position
(10.80743,1.59222,0), yaw 180, FOV 58.5, near .05/far 1000, viewport 1201x685,
TAA off, actual PT off and ray-query shadows off, and fully resident textures.
Only clustered_lighting differs. No builds/tests ran during sampling. Every
window has >=180 warm frames and 12 distinct advancing latest completed-frame
snapshots. Three paired windows yield 36 samples per mode across two sessions
(PIDs 1484 and 26236). GPU results preserve delayed frame/generation identity.
The minimized window was confirmed by IsIconic=true; its repeated-frame control
window is explicitly excluded and retained as diagnostic data.

| Metric | Brute force p50 / p95 ms | Clustered p50 / p95 ms |
| --- | --- | --- |
| Lighting GPU | 2.264 / 2.599 | 0.813 / 1.366 |
| Total reported GPU scopes | 4.921 / 5.868 | 3.959 / 5.308 |
| Lighting CPU scope | 0.131 / 0.253 | 0.121 / 0.210 |
| Cached assignment preparation | 0.0050 / 0.0077 | 0.0049 / 0.0064 |
| Storage upload CPU | 0.0218 / 0.0336 | 0.0347 / 0.0720 |
| Render-thread work | 5.470 / 9.485 | 5.765 / 8.687 |
| Total frame including pacing | 12.832 / 23.364 | 11.904 / 20.574 |

Lighting GPU reduction is about 64% by pooled median, with paired median
reductions 75.75%, 64.05%, 46.58%. Pacing and variance preclude a general FPS
speedup claim; both paths already render in realtime at these median costs.
First accepted candidate-frame CPU assignment was 1.4745/2.7854/3.1226 ms,
not a measured moving-camera throughput result. The camera/lighting mutation
correctness corpus passes, but moving-workload performance remains open.

Upload payloads are 98,496 bytes brute force and about 249,268 bytes clustered.
The shared frame buffer capacity retains its high-water size across modes.
Observed local GPU memory medians (~2.84 vs ~2.80 GiB) include renderer rollback,
AS and driver pools; that difference is not a clustering memory-saving claim.
CPU cache RSS was not measured. GPU clock/power state was not locked.

Raw windows and aggregate: build/rg6-perf-accepted-sponza259-{control,clustered}-*.json
(excluding control-1), build/rg6-accepted-performance-summary.json. Runtime
snapshots and session identities: build/rg6-final-runtime-evidence.json.
Captures are retained only under save/screenshots/validation/rg6-*.png and are
not committed. Final depth-filter images match the retained brute-force image
exactly on both APIs. Vulkan validation-enabled Sponza-259 hybrid frames also
pass; rebuilt optimized hybrid frames pass separately after sampling. Runtime
was returned to raster with clustering on and all 259 lights for the user.
Canonical Sponza PT (1 spp, 8 continuation bounces) was checked earlier; the final
private clustering change does not execute in that independent path.

## Commands, ownership review and remaining scope

Actual final affected build/test commands (matching earlier unchanged previews):

```powershell
cmake --build build --config Debug --target KimPeanutEngine RenderSystemTest -- /m:1
ctest --test-dir build -C Debug -R '^(ClusteredLightingTest|DeferredLightingPassTest)\.' --output-on-failure
cmake --build build --config RelWithDebInfo --target KimPeanutEngine -- /m:1
```

147 unique affected cases passed earlier; the 11 cluster/fallback cases were
rerun successfully after each final private algorithm change. Broader unaffected
checks were reused. Debug/optimized engine and CPU helper builds passed, retaining
the existing LNK4098 warning noted above. No full repository CTest was required.

Reused LightWorld encoding/shadow resolution, RenderCamera matrices, the deferred
pass owner, frame-slot upload lifetime, and native buffer/descriptor owners.
Frustum/candidate algorithms and exact-input CPU cache stay together in the
focused Render/light owner. Native types stay below Graphics. No module dependency
or worker-thread change was introduced. FrameContext owns uploaded handles; its
fence-safe recycling and cleanup precede backend teardown.

Final structural placement passes for the exact affected source paths in
build/rg6-placement-scoped-accepted.log. A broader diagnostic scan found eight
existing native factory includes in common/{mesh_manager,render_backend,
sampler_manager,texture_manager}.cpp; all four files match HEAD exactly. These
are recorded as pre-existing structural-check exceptions, not silently repaired.
The actual task diff was reviewed for ownership, API, dependency and lifetime
changes, including preservation of old capability aggregate initialization.

Unverified/follow-up: normal window close (MCP stop is force stop), full-capacity
and projection/grid stress beyond scoped cases, and matched moving-camera/light
performance. GPU cluster assignment is intentionally a measured later slice.
No GI, async queues, aliasing, fusion, indirect draws or new GPU owner was added.
Unrelated Live2D changes remain excluded from the requested commit.

## Changed files for this goal

- `.spec/journal/2026-12-04-render-graph-rg6.md`
- `.spec/specs/render-graph-rg6.md`
- `asset/level/rg6_many_lights.level`
- `asset/level/rg6_sponza_lights.level`
- `asset/pipeline/features/lighting/lighting.renderpipeline`
- `asset/shader/deferred_lighting.frag`
- `docs/render/render_graph/.plan/RG6.md`
- `docs/render/render_graph/PLANS.md`
- `docs/render/render_graph/TODO.md`
- `docs/render/render_graph/overview.md`
- `docs/render/render_graph/references.md`
- `docs/status.md`
- `engine/runtime/core/math/matrix4.tpp`
- `engine/runtime/graphics/backend/common/buffer_types.cpp`
- `engine/runtime/graphics/backend/common/buffer_types.h`
- `engine/runtime/graphics/backend/common/graphics_capabilities.h`
- `engine/runtime/graphics/backend/common/resource_binding.h`
- `engine/runtime/graphics/backend/opengl/opengl_backend.cpp`
- `engine/runtime/graphics/backend/opengl/opengl_descriptorset.cpp`
- `engine/runtime/graphics/backend/vulkan/vulkan_backend.cpp`
- `engine/runtime/graphics/backend/vulkan/vulkan_descriptor_set_manager.cpp`
- `engine/runtime/graphics/backend/vulkan/vulkan_descriptor_set_manager.h`
- `engine/runtime/render/CMakeLists.txt`
- `engine/runtime/render/deferred_renderer.cpp`
- `engine/runtime/render/frame_context.cpp`
- `engine/runtime/render/frame_context.h`
- `engine/runtime/render/light/clustered_lighting.cpp`
- `engine/runtime/render/light/clustered_lighting.h`
- `engine/runtime/render/light/light_gpu_data.cpp`
- `engine/runtime/render/light/light_gpu_data.h`
- `engine/runtime/render/passes/deferred_lighting_pass.cpp`
- `engine/runtime/render/passes/deferred_lighting_pass.h`
- `engine/runtime/render/render_camera.h`
- `engine/runtime/render/render_graph/render_graph_executor.cpp`
- `engine/runtime/render/render_pass_declaration.cpp`
- `engine/test/support/fake_render_backend.h`
- `engine/test/unit/graphics/graphics_contract_test.cpp`
- `engine/test/unit/math/math_test.cpp`
- `engine/test/unit/render/CMakeLists.txt`
- `engine/test/unit/render/clustered_lighting_test.cpp`
- `engine/test/unit/render/render_graph_executor_test.cpp`
- `engine/test/unit/render/render_system_test.cpp`
