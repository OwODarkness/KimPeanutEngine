add_library(RuntimeRenderCommand STATIC
    render_command_provider.cpp
    render_graph_command_provider.cpp
    pipeline_workflow_commands.cpp
    render_screenshot_command_provider.cpp)
target_include_directories(RuntimeRenderCommand PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../..)
target_link_libraries(RuntimeRenderCommand PUBLIC RuntimeCommand Render RenderSettings PRIVATE KP::NlohmannJson)
