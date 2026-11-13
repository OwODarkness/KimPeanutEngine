# EditorLib is the backend-agnostic editor-tool layer. EditorUILib owns ImGui,
# WSI, and graphics-API-specific UI renderers; keeping it separate prevents
# Vulkan/OpenGL implementation dependencies from leaking into editor tools.
# Sources are listed explicitly through target_sources (no GLOB). main.cpp is
# the exe entry (root CMakeLists.txt) and deliberately stays out of both libs.
add_library(EditorLib STATIC
    editor.cpp
    editor_application_host.cpp
    log/editor_log_component.cpp
)

add_library(EditorUILib STATIC)

add_subdirectory(context)
add_subdirectory(ui)
add_subdirectory(startup)
add_subdirectory(scene)
add_subdirectory(workspace)
add_subdirectory(platform)
add_subdirectory(settings)
add_subdirectory(profile)
add_subdirectory(actor)
add_subdirectory(asset)

target_include_directories(EditorLib PUBLIC
    ${CMAKE_SOURCE_DIR}/engine
)

target_include_directories(EditorUILib PUBLIC
    ${CMAKE_SOURCE_DIR}/engine
)

target_compile_definitions(EditorUILib PRIVATE
    $<$<CONFIG:Debug>:KPENGINE_BUILD_CONFIGURATION_DEBUG>
    $<$<CONFIG:Release>:KPENGINE_BUILD_CONFIGURATION_RELEASE>
    $<$<CONFIG:RelWithDebInfo>:KPENGINE_BUILD_CONFIGURATION_RELWITHDEBINFO>
    $<$<CONFIG:MinSizeRel>:KPENGINE_BUILD_CONFIGURATION_MINSIZEREL>
)

target_link_libraries(EditorLib PRIVATE RuntimeLib EditorUILib LogEditor SettingsEditor
    EditorSettingsConfigLib KP::ImGui)
target_link_libraries(EditorUILib PRIVATE RuntimeLib RuntimeCommand RuntimeCommandEditor Input ImageIO KP::ImGui KP::Glfw KP::Glad KP::Vulkan KP::NlohmannJson EditorUIPlatform AssetEditor EditorFileDialogs)
target_link_libraries(EditorUILib PRIVATE GameplayEditor)
target_link_libraries(EditorUILib PRIVATE EditorUISessionLib)
target_link_libraries(EditorUILib PRIVATE UIWidgets UIPresentation UIBackendImGui EditorUiHostLib EditorIcons EditorStartupLib SceneEditorLib Config)
target_link_libraries(EditorUILib PRIVATE EditorWorkspaceLib EditorWorkspaceSettingsLib)
