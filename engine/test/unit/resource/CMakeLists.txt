add_executable(ResourceUnitTest resource_test.cpp)
target_link_libraries(ResourceUnitTest PRIVATE Resource KP::GoogleTest)
include(GoogleTest)
gtest_discover_tests(ResourceUnitTest PROPERTIES LABELS "resource")

add_executable(ClusterGeometryTest cluster_geometry_test.cpp cluster_cut_test.cpp)
target_link_libraries(ClusterGeometryTest PRIVATE ClusterGeometry AssetImport AssetRuntime KP::GoogleTest)
add_custom_command(TARGET ClusterGeometryTest POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/third_party/assimp/bin/assimp-vc143-mt.dll
        $<TARGET_FILE_DIR:ClusterGeometryTest>)
gtest_discover_tests(ClusterGeometryTest PROPERTIES LABELS "resource;cluster_geometry")
