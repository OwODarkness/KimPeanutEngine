add_executable(AnimationUnitTest animation_test.cpp viewer_state_test.cpp viewer_ui_test.cpp)
target_link_libraries(AnimationUnitTest PRIVATE AnimationEditorUI AnimationImport UIRecordingBackend KP::GoogleTest)
target_compile_definitions(AnimationUnitTest PRIVATE
    KP_ANIMATION_FIXTURE="${CMAKE_SOURCE_DIR}/asset/animation/beacon.gltf")
add_custom_command(TARGET AnimationUnitTest POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/third_party/assimp/bin/assimp-vc143-mt.dll
        $<TARGET_FILE_DIR:AnimationUnitTest>)
include(GoogleTest)
gtest_discover_tests(AnimationUnitTest PROPERTIES LABELS "animation")
