add_executable(Scene3DHostTest
    scene3d_host_test.cpp)

target_link_libraries(Scene3DHostTest PRIVATE
    RuntimeLib KP::GoogleTest)

add_custom_command(TARGET Scene3DHostTest POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/third_party/assimp/bin/assimp-vc143-mt.dll
        $<TARGET_FILE_DIR:Scene3DHostTest>
)

include(GoogleTest)
gtest_discover_tests(Scene3DHostTest PROPERTIES LABELS "scene3d")
