add_library(AnimationRuntime STATIC runtime/animation.cpp)
target_include_directories(AnimationRuntime PUBLIC
    "${CMAKE_SOURCE_DIR}/engine"
    "${CMAKE_SOURCE_DIR}/engine/runtime"
    "${CMAKE_SOURCE_DIR}/engine/runtime/core")
target_link_libraries(AnimationRuntime PUBLIC Math ImageIO)

add_library(AnimationImport STATIC asset/animation_import.cpp)
target_link_libraries(AnimationImport PUBLIC AnimationRuntime PRIVATE KP::Assimp)

add_library(AnimationSession STATIC viewer_state.cpp)
target_link_libraries(AnimationSession PUBLIC AnimationRuntime PRIVATE AnimationImport)

add_library(AnimationEditorUI STATIC
    editor/viewer_ui.cpp
    editor/viewer_timeline.cpp)
target_link_libraries(AnimationEditorUI PUBLIC AnimationSession UIWidgets PRIVATE EditorFileDialogs)

add_library(AnimationViewer STATIC animation_viewer_host.cpp render/animation_renderer.cpp)
target_link_libraries(AnimationViewer PUBLIC AnimationSession RuntimeLib
    PRIVATE Render RuntimeScreenshotCommand EditorUiHostLib AnimationEditorUI)

add_library(AnimationRegistration OBJECT animation_registration.cpp)
target_link_libraries(AnimationRegistration PRIVATE AnimationViewer ModuleBootstrap)
