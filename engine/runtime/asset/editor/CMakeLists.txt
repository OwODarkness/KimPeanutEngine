add_library(AssetEditor STATIC
    asset_browser_model.cpp
    asset_browser_view.cpp
    asset_reference_view_model.cpp
    asset_reference_view.cpp
)
target_link_libraries(AssetEditor PUBLIC UIWidgets)
target_include_directories(AssetEditor PUBLIC
    "${CMAKE_SOURCE_DIR}/engine"
    "${CMAKE_SOURCE_DIR}/engine/runtime"
    "${CMAKE_SOURCE_DIR}/engine/runtime/core"
)
