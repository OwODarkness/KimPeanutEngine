include(Meshoptimizer)
add_library(ClusterGeometryProduct STATIC cluster_geometry_product.cpp cluster_cut.cpp)
target_include_directories(ClusterGeometryProduct PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(ClusterGeometryProduct PUBLIC Data AssetProduct)
add_library(ClusterGeometry STATIC cluster_geometry.cpp)
target_include_directories(ClusterGeometry PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_include_directories(ClusterGeometry PRIVATE ${kp_meshoptimizer_SOURCE_DIR}/demo)
target_link_libraries(ClusterGeometry PUBLIC ClusterGeometryProduct PRIVATE KP::Meshoptimizer)

add_library(Resource STATIC 
    shader_compiler.cpp
    spirv_compiler.cpp
    preprocess_operation.cpp
    shader_cache.cpp
    shader_processor.cpp
    resource_pipeline.cpp
    pipeline_processor.cpp
    environment_ibl_processor.cpp
    utility.cpp
)
target_include_directories(Resource PUBLIC
${CMAKE_CURRENT_SOURCE_DIR}/..
)
target_link_libraries(Resource PRIVATE Asset Log Data Base Config KP::Shaderc KP::MagicEnum KP::NlohmannJson)
