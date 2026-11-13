add_library(EditorStartupLib STATIC
    startup_icosahedron.cpp
    startup_loading_view.cpp
    startup_loading_view_model.cpp
    startup_profiler_view.cpp
)
target_include_directories(EditorStartupLib PUBLIC ${CMAKE_SOURCE_DIR}/engine)
target_compile_definitions(EditorStartupLib PRIVATE
    $<$<CONFIG:Debug>:KPENGINE_BUILD_CONFIGURATION_DEBUG>
    $<$<CONFIG:Release>:KPENGINE_BUILD_CONFIGURATION_RELEASE>
    $<$<CONFIG:RelWithDebInfo>:KPENGINE_BUILD_CONFIGURATION_RELWITHDEBINFO>
    $<$<CONFIG:MinSizeRel>:KPENGINE_BUILD_CONFIGURATION_MINSIZEREL>
)
target_include_directories(EditorStartupLib PUBLIC ${CMAKE_SOURCE_DIR}/engine/runtime)
target_link_libraries(EditorStartupLib PUBLIC UIWidgets Base PRIVATE EditorIcons Math Platform)
