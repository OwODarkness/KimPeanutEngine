# Skeletal animation viewer

Deliver AN0–4 as an independent preview session. A user can open a rigged
glTF, GLB or FBX, inspect the hierarchy, choose a clip and pause or scrub the
deformed mesh. A failed import leaves the last usable model intact.

## Ownership

- AssimpModelDecoder::ProcessMesh and NativeModel V3 flatten and reorder static
  vertices. Use Assimp in an Animation asset importer to preserve nodes, skin
  offsets, per-vertex influences, material colors and clips in an immutable
  session product. Keep the existing archive and static vertex ABI unchanged.
- Reuse Core Math for independent instance poses. Piccolo at f5053707
  (`engine/source/runtime/function/framework/component/animation/animation_component.cpp`)
  similarly separates the shared skeleton definition from the live pose.
- Follow the Panel and Live2D owned-window hosts. A registered animation viewer
  owns the preview camera and session state. EditorUiHost presents the offscreen
  target using the neutral UI API. The renderer owns its RHI handles and
  FrameContext owns transient bindings. Retire resources only after submission
  completes. Scene3D gameplay, ray tracing and archive publication are deferred.
- A Vulkan pilot showed that Engine::RenderViewerThreadFunc always reported
  Live2D and StartupCoordinator rejected readiness because no level was
  promoted. Let an owned-window host enter presentation activation directly
  after its presentation is initialized. Keep Scene3D on its full phase path.

## Checks

Test import, hierarchy, sampled transforms, playback, invalid files and launch
arguments. Build the engine and relevant consumers in Debug. Exercise the
original sample and external Fox GLB, check Vulkan validation and OpenGL
screenshots, and smoke the existing textured Sponza path. Check placement and
review the diff. See the [engine host plan](../../docs/engine/PLANS.md).
