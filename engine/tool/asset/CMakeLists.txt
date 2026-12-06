add_executable(KimPeanutAssetTool
    asset_tool_main.cpp
)

target_link_libraries(KimPeanutAssetTool PRIVATE AssetImport ClusterGeometry)
get_target_property(KP_MESHOPT_SOURCE meshoptimizer SOURCE_DIR)
add_custom_command(TARGET KimPeanutAssetTool POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:KimPeanutAssetTool>/licenses"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${KP_MESHOPT_SOURCE}/LICENSE.md"
        "$<TARGET_FILE_DIR:KimPeanutAssetTool>/licenses/meshoptimizer.txt")

if(TARGET Live2DImport)
    target_link_libraries(KimPeanutAssetTool PRIVATE Live2DImport)
    target_compile_definitions(KimPeanutAssetTool PRIVATE KPENGINE_ASSET_TOOL_HAS_LIVE2D=1)
endif()

if(TARGET PanelImport)
    target_link_libraries(KimPeanutAssetTool PRIVATE PanelImport)
    target_compile_definitions(KimPeanutAssetTool PRIVATE KPENGINE_ASSET_TOOL_HAS_PANEL=1)
endif()

copy_runtime_dependencies(KimPeanutAssetTool)
