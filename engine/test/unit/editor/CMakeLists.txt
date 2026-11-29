add_executable(EditorUILifecycleTest
    editor_ui_lifecycle_test.cpp
    editor_console_interaction_test.cpp
)

target_include_directories(EditorUILifecycleTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine
    ${CMAKE_SOURCE_DIR}/engine/runtime
    ${CMAKE_SOURCE_DIR}/engine/runtime/core
)

target_link_libraries(EditorUILifecycleTest PRIVATE
    EditorUILib
    UIWidgets UIBackendImGui
    KP::ImGui
    KP::GoogleTest
)

add_custom_command(TARGET EditorUILifecycleTest POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/third_party/assimp/bin/assimp-vc143-mt.dll
        $<TARGET_FILE_DIR:EditorUILifecycleTest>
)

include(GoogleTest)
gtest_discover_tests(EditorUILifecycleTest PROPERTIES LABELS "editor")

add_executable(SceneEditorApplicationHostTest
    editor_application_host_test.cpp
)
target_include_directories(SceneEditorApplicationHostTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine
    ${CMAKE_SOURCE_DIR}/engine/runtime
    ${CMAKE_SOURCE_DIR}/engine/runtime/core
)
target_link_libraries(SceneEditorApplicationHostTest PRIVATE
    EditorLib
    KP::GoogleTest
)
add_custom_command(TARGET SceneEditorApplicationHostTest POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/third_party/assimp/bin/assimp-vc143-mt.dll
        $<TARGET_FILE_DIR:SceneEditorApplicationHostTest>
)
include(GoogleTest)
gtest_discover_tests(SceneEditorApplicationHostTest PROPERTIES LABELS "editor;runtime")

add_executable(UiRecordingContractTest
    ui_recording_contract_test.cpp
)
target_include_directories(UiRecordingContractTest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/ui_poison
    ${CMAKE_SOURCE_DIR}/engine/editor/ui/api
)
target_include_directories(UiRecordingContractTest BEFORE PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/ui_poison
)
target_link_libraries(UiRecordingContractTest PRIVATE
    UIWidgets UIPresentation UIRecordingBackend KP::GoogleTest
)
include(GoogleTest)
gtest_discover_tests(UiRecordingContractTest PROPERTIES LABELS "editor;ui")

add_executable(EditorProfileBarUnitTest
    editor_profile_bar_test.cpp
)
target_include_directories(EditorProfileBarUnitTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine
    ${CMAKE_SOURCE_DIR}/engine/runtime
    ${CMAKE_SOURCE_DIR}/engine/runtime/core
)
target_link_libraries(EditorProfileBarUnitTest PRIVATE
    EditorUILib UIRecordingBackend KP::ImGui KP::GoogleTest
)
gtest_discover_tests(EditorProfileBarUnitTest PROPERTIES LABELS "editor;ui")

add_executable(EditorIconsTest editor_icons_test.cpp)
target_include_directories(EditorIconsTest BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/ui_poison)
target_link_libraries(EditorIconsTest PRIVATE EditorIcons KP::GoogleTest)
gtest_discover_tests(EditorIconsTest PROPERTIES LABELS "editor;ui")

add_executable(AudioEditorWidgetsTest audio_editor_widgets_test.cpp)
target_include_directories(AudioEditorWidgetsTest BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/ui_poison)
target_link_libraries(AudioEditorWidgetsTest PRIVATE
    AudioEditorWidgets UIPresentation UIRecordingBackend KP::GoogleTest)
gtest_discover_tests(AudioEditorWidgetsTest PROPERTIES LABELS "editor;ui;audio")

add_executable(SettingsPropertyFieldsTest
    settings_property_fields_test.cpp
)
target_include_directories(SettingsPropertyFieldsTest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/ui_poison
    ${CMAKE_SOURCE_DIR}/engine/runtime/settings/editor
)
target_include_directories(SettingsPropertyFieldsTest BEFORE PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/ui_poison
)
target_link_libraries(SettingsPropertyFieldsTest PRIVATE
    SettingsPropertyFields UIPresentation UIRecordingBackend KP::GoogleTest
)
include(GoogleTest)
gtest_discover_tests(SettingsPropertyFieldsTest PROPERTIES LABELS "editor;ui;settings")

add_executable(EditorLoadingIcosahedronTest
    editor_loading_icosahedron_test.cpp
    ${CMAKE_SOURCE_DIR}/engine/editor/startup/startup_icosahedron.cpp
)

target_include_directories(EditorLoadingIcosahedronTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine
)

target_link_libraries(EditorLoadingIcosahedronTest PRIVATE
    Math
    KP::GoogleTest
)

include(GoogleTest)
gtest_discover_tests(EditorLoadingIcosahedronTest PROPERTIES LABELS "editor")

add_executable(ActorEditorModelUnitTest
    actor_editor_model_test.cpp
)

target_include_directories(ActorEditorModelUnitTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine
    ${CMAKE_SOURCE_DIR}/engine/runtime
    ${CMAKE_SOURCE_DIR}/engine/runtime/core
)

target_link_libraries(ActorEditorModelUnitTest PRIVATE
    GameplayEditor UIPresentation UIRecordingBackend
    KP::GoogleTest
)

include(GoogleTest)
gtest_discover_tests(ActorEditorModelUnitTest PROPERTIES LABELS "editor")

# The tool-row model is ImGui-free by design, so this target links no ImGui and
# compiles the model source directly. If it ever starts pulling imgui.h, the
# layering has been broken and this build will say so.
#
# The layout model is compiled in as well because the placement drop rule asks it which
# region is under the cursor. Also ImGui-free, so the layering check still holds.
add_executable(EditorToolRowModelUnitTest
    editor_tool_row_model_test.cpp
    editor_panel_content_test.cpp
    ${CMAKE_SOURCE_DIR}/engine/editor/ui/component/editor_tool_row_model.cpp
    ${CMAKE_SOURCE_DIR}/engine/editor/ui/component/editor_layout_model.cpp
)

target_include_directories(EditorToolRowModelUnitTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine
)

target_link_libraries(EditorToolRowModelUnitTest PRIVATE
    KP::GoogleTest
)

include(GoogleTest)
gtest_discover_tests(EditorToolRowModelUnitTest PROPERTIES LABELS "editor")

add_executable(EditorPanelCommandProviderUnitTest
    editor_panel_command_provider_test.cpp
    ${CMAKE_SOURCE_DIR}/engine/editor/ui/editor_panel_command_provider.cpp
)

target_include_directories(EditorPanelCommandProviderUnitTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine
)

target_link_libraries(EditorPanelCommandProviderUnitTest PRIVATE
    RuntimeCommand
    KP::GoogleTest
)

include(GoogleTest)
gtest_discover_tests(EditorPanelCommandProviderUnitTest PROPERTIES LABELS "editor")

add_executable(EditorSettingsModelUnitTest
    editor_settings_model_test.cpp
)

target_include_directories(EditorSettingsModelUnitTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine
    ${CMAKE_SOURCE_DIR}/engine/runtime
    ${CMAKE_SOURCE_DIR}/engine/runtime/settings/editor
    ${CMAKE_SOURCE_DIR}/engine/runtime/core
)

target_link_libraries(EditorSettingsModelUnitTest PRIVATE
    SettingsEditor
    UIPresentation UIRecordingBackend
    KP::GoogleTest
)

include(GoogleTest)
gtest_discover_tests(EditorSettingsModelUnitTest PROPERTIES LABELS "editor")

# The layout model is ImGui-free by design, so this target links no ImGui and compiles
# the model source directly. If it ever starts pulling imgui.h, the layering has been
# broken and this build will say so.
#
# The tool-row model is compiled in as well because it is what the persisted placements
# are applied to. Also ImGui-free, so the layering check still holds.
add_executable(EditorLayoutModelUnitTest
    editor_layout_model_test.cpp
    ${CMAKE_SOURCE_DIR}/engine/editor/ui/component/editor_layout_model.cpp
    ${CMAKE_SOURCE_DIR}/engine/editor/ui/component/editor_tool_row_model.cpp
    ${CMAKE_SOURCE_DIR}/engine/editor/settings/editor_layout_settings.cpp
)

target_include_directories(EditorLayoutModelUnitTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine
)

# NlohmannJson is header-only and is needed only by the persistence round-trip; it pulls
# in no ImGui. The settings parser deliberately does not log, so no Log lib is needed and
# the caller owns the diagnostic it returns.
target_link_libraries(EditorLayoutModelUnitTest PRIVATE
    KP::GoogleTest
    KP::NlohmannJson
)

include(GoogleTest)
gtest_discover_tests(EditorLayoutModelUnitTest PROPERTIES LABELS "editor")

add_executable(EditorWorkspaceUnitTest
    editor_workspace_test.cpp
    editor_workspace_imgui_interaction_test.cpp
)
target_include_directories(EditorWorkspaceUnitTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine
)
target_link_libraries(EditorWorkspaceUnitTest PRIVATE
    EditorWorkspaceLib
    EditorWorkspaceSettingsLib
    UIRecordingBackend
    UIBackendImGui
    UIPresentation
    KP::ImGui
    KP::GoogleTest
)
include(GoogleTest)
gtest_discover_tests(EditorWorkspaceUnitTest PROPERTIES LABELS "editor;workspace")

add_executable(EditorWorkspaceCommandProviderUnitTest
    editor_workspace_command_provider_test.cpp
)
target_include_directories(EditorWorkspaceCommandProviderUnitTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine
)
target_link_libraries(EditorWorkspaceCommandProviderUnitTest PRIVATE
    EditorUILib
    RuntimeCommand
    KP::GoogleTest
)
include(GoogleTest)
gtest_discover_tests(EditorWorkspaceCommandProviderUnitTest PROPERTIES LABELS "editor;workspace;command")

# The asset browser model is ImGui-free AND Asset-library-free by design: it compiles its
# own source and links only KP::GoogleTest, so a dependency on either — or a call into
# Asset's validator — is a build error rather than a review finding. It includes the frozen
# catalog contract for its value types, which is why engine/runtime is on the include path.
add_executable(AssetBrowserModelUnitTest
    asset_browser_model_test.cpp
)

target_include_directories(AssetBrowserModelUnitTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine
    ${CMAKE_SOURCE_DIR}/engine/runtime
    ${CMAKE_SOURCE_DIR}/engine/runtime/core
)

target_link_libraries(AssetBrowserModelUnitTest PRIVATE
    AssetEditor
    UIPresentation
    UIRecordingBackend
    KP::GoogleTest
)

include(GoogleTest)
gtest_discover_tests(AssetBrowserModelUnitTest PROPERTIES LABELS "editor")

# The reference view model is a pure Editor projection. It links the browser model
# only to provide the immutable snapshot source and keeps all traversal independent
# of ImGui and the Asset runtime.
add_executable(AssetReferenceViewModelUnitTest
    asset_reference_view_model_test.cpp
)

target_include_directories(AssetReferenceViewModelUnitTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine
    ${CMAKE_SOURCE_DIR}/engine/runtime
    ${CMAKE_SOURCE_DIR}/engine/runtime/core
)

target_link_libraries(AssetReferenceViewModelUnitTest PRIVATE
    AssetEditor
    KP::GoogleTest
)

include(GoogleTest)
gtest_discover_tests(AssetReferenceViewModelUnitTest PROPERTIES LABELS "editor")

add_executable(AssetEditorViewTest asset_editor_view_test.cpp)
target_include_directories(AssetEditorViewTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine
    ${CMAKE_SOURCE_DIR}/engine/runtime
    ${CMAKE_SOURCE_DIR}/engine/runtime/core
)
target_link_libraries(AssetEditorViewTest PRIVATE
    AssetEditor UIPresentation UIRecordingBackend KP::GoogleTest
)
include(GoogleTest)
gtest_discover_tests(AssetEditorViewTest PROPERTIES LABELS "editor;ui;asset")

add_executable(StartupProfilerViewTest startup_profiler_view_test.cpp)
target_include_directories(StartupProfilerViewTest PRIVATE ${CMAKE_SOURCE_DIR}/engine)
target_link_libraries(StartupProfilerViewTest PRIVATE
    EditorStartupLib UIPresentation UIRecordingBackend KP::GoogleTest
)
include(GoogleTest)
gtest_discover_tests(StartupProfilerViewTest PROPERTIES LABELS "editor;ui;startup")

add_executable(SceneCameraSettingsViewTest scene_camera_settings_view_test.cpp)
target_include_directories(SceneCameraSettingsViewTest PRIVATE ${CMAKE_SOURCE_DIR}/engine)
target_link_libraries(SceneCameraSettingsViewTest PRIVATE
    SceneEditorLib UIPresentation UIRecordingBackend KP::GoogleTest
)
include(GoogleTest)
gtest_discover_tests(SceneCameraSettingsViewTest PROPERTIES LABELS "editor;ui;scene")

add_executable(SceneEditorWorkspacePresetTest
    scene_editor_workspace_preset_test.cpp
)
target_include_directories(SceneEditorWorkspacePresetTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine
)
target_link_libraries(SceneEditorWorkspacePresetTest PRIVATE
    SceneEditorLib EditorWorkspaceLib RenderEditor
    KP::GoogleTest
)
include(GoogleTest)
gtest_discover_tests(SceneEditorWorkspacePresetTest PROPERTIES LABELS "editor;workspace;scene")
