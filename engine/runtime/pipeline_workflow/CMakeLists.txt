add_library(RuntimePipelineWorkflow STATIC
    pipeline_workflow.cpp
    pipeline_index.cpp
    pipeline_validation.cpp)
target_include_directories(RuntimePipelineWorkflow PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_link_libraries(RuntimePipelineWorkflow PUBLIC Render PRIVATE Resource AssetRuntime KP::NlohmannJson)
