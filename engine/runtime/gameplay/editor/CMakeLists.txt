add_library(GameplayEditor STATIC
    actor_editor_model.cpp
    actor_property_widget.cpp
    actor_inspector_view.cpp
    actor_outliner_view.cpp
)

target_include_directories(GameplayEditor PUBLIC
    ${CMAKE_SOURCE_DIR}/engine
    ${CMAKE_SOURCE_DIR}/engine/runtime
    ${CMAKE_SOURCE_DIR}/engine/editor/ui/api/editor_ui
)

target_link_libraries(GameplayEditor
    PUBLIC GameplayEditorBridge UIWidgets
)
