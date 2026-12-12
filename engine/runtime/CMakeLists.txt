
add_subdirectory(core)
add_subdirectory(reflection)
add_subdirectory(platform)
add_subdirectory(window)
add_subdirectory(graphics)
add_subdirectory(input)
add_subdirectory(physics)
add_subdirectory(render)
add_subdirectory(gameplay)
add_subdirectory(image_io)
add_subdirectory(asset)
add_subdirectory(audio)
add_subdirectory(signal)
add_subdirectory(bootstrap)
add_subdirectory(command)
add_subdirectory(gameplay_command)
add_subdirectory(script)
add_subdirectory(screenshot)
add_subdirectory(level)
add_subdirectory(stats)
add_subdirectory(settings)
add_subdirectory(pipeline_workflow)

add_library(RuntimeLib STATIC
    engine.cpp
    application/scene_3d_host.cpp
    application/scene_3d_registration.cpp
    host/application_host.cpp
    launch_options.cpp
    runtime_global_context.cpp
    runtime_startup.cpp
    render_asset_preparer.cpp
    )

target_include_directories(RuntimeLib PUBLIC
${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(RuntimeLib PUBLIC Core Graphics Script Signal RuntimeSettings PRIVATE Window Input Render RenderSettings Gameplay GameplayReflection GameplayEditorBridge RuntimeLevel Bootstrap Platform ImageIO RuntimeScreenshot RuntimeCommand RuntimeScreenshotCommand RuntimeWindowCommand RuntimePerformanceStatsCommand RuntimeGameplayCommand RuntimeRenderCommand RuntimeLevelCommand RuntimePipelineWorkflow)
