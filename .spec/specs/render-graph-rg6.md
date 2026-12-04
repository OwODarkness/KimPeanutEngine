# RG6 — CPU clustered local lighting

- Status: implemented; scoped correctness/performance verified (2026-12-04).
- Parent: [RG6](../../docs/render/render_graph/.plan/RG6.md).

## Objective and boundary

Implement conservative CPU assignment and deferred shader consumption on Vulkan
and OpenGL. Clustered and brute-force paths share the same admitted light set,
including a bounded expanded capacity. GPU assignment and realtime GI are later work.

## Ownership and reuse gate

Operation: prepare frame lighting records, conservatively assign local lights,
upload bounded storage, and evaluate the identical light semantics in either path.
Inspected LightWorld, light_gpu_data, DeferredLightingPass, FrameContext,
RenderCamera, common resource bindings, and both native descriptor/buffer owners.
Extend light_gpu_data for shared encoding; a focused Render/light cluster builder
owns pure assignment/ABI. DeferredLightingPass selects policy and consumes it.
FrameContext reuses frame-slot lifetime; Graphics extends existing buffer and
descriptor owners. No light math in backends and no Asset/Render dependency change.

Filament Froxelizer.h at 863e7d72420e99f4efbed8cafa6a343f3407018d was inspected:
separate prepare, assignment, CPU-readable records and commit. Adopt that split,
not its packed limits or buffer assumptions. Placement evidence is recorded in
build/rg6-placement-before.log (generated, not committed).

## Invariants and intended implementation

- One bounded versioned storage payload at binding 4 contains light records and
  cluster lists; legacy light ABI remains available to existing consumers.
- CPU view-space AABBs enclosing each frustum cell conservatively intersect point
  spheres and spot range spheres. Exact cone/range tests stay in the shader.
- Perspective logarithmic and orthographic linear depth use explicit positive
  view depth. Jitter is included in assignment and lookup consistently.
- Directionals have a global list. Out-of-domain and overflowing cells evaluate
  the entire admitted light set; no contributing light is silently discarded.
- Low-light/disabled/invalid-grid paths use the same storage-based brute force.
- CPU-uploaded storage is a retained external read of the native lighting pass,
  just like its current frame uniforms; no compute write or hidden GPU hazard.
- Frame-slot buffers recycle only at the existing fence-safe Begin boundary.

## Acceptance and validation

- Pure assignment tests establish no false negatives at deterministic samples,
  projection/range boundaries, motion/jitter, overlap, overflow and invalid inputs.
- Common buffer/binding contracts and direct Render consumers pass scoped tests.
- Debug Vulkan validation and OpenGL compare base_color/scene_color against the
  same-light brute-force path on textured Sponza and a many-light fixture.
- Exercise allocation fallback/rejection and frame-slot reuse/lifetime.
- Rebuild RelWithDebInfo; measure paired windows without concurrent builds/tests:
  assignment/upload CPU, lighting GPU, total frame, memory and list statistics.
  Freeze comparator tolerances and sample protocol before accepting measurements.

## Scoped completion

147 unique affected contract/consumer cases pass; the 11 cluster/fallback cases
were rerun after the final private CPU optimization. Vulkan/OpenGL Sponza-259
images match brute force. Three paired rebuilt RelWithDebInfo windows establish
lighting GPU benefit under fixed-camera raster conditions. Detailed source/build
identities, sample exclusions, metrics and capture names are in the
[journal](../journal/2026-12-04-render-graph-rg6.md).

Extended moving-workload performance, full-capacity stress and normal-close
checks remain open. GPU assignment remains gated; no full RG8 completion is
claimed. Unrelated Live2D changes are preserved. The user requested a focused RG6 commit
after completion and journal recording.
