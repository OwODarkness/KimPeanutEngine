add_library(SceneEditorLib STATIC
    scene_camera_settings_view.cpp
    scene_editor_diagnostics.cpp
    scene_editor_workspace.cpp
    scene_transform_gizmo.cpp
    scene_viewport_view.cpp
)
target_include_directories(SceneEditorLib PUBLIC
    ${CMAKE_SOURCE_DIR}/engine
    ${CMAKE_SOURCE_DIR}/engine/runtime
    ${CMAKE_SOURCE_DIR}/engine/runtime/core
)
target_link_libraries(SceneEditorLib
    PUBLIC UIWidgets EditorWorkspaceModelLib
    PRIVATE EditorWorkspaceLib GameplayEditor Input Render RenderEditor Window
)
