add_executable(
    RenderPassScheduleTest
    mesh_proxy_test.cpp
    render_world_test.cpp
    frustum_test.cpp
    scene_visibility_test.cpp
    scene_draw_list_test.cpp
    shadow_pass_utils_test.cpp
    material_system_test.cpp
    material_asset_resolver_test.cpp
    render_resource_resolver_test.cpp
    environment_ibl_processor_test.cpp
    prepared_render_asset_catalog_test.cpp
    render_source_registry_test.cpp
    light_source_registry_test.cpp
    camera_source_registry_test.cpp
    particle_source_registry_test.cpp
    environment_source_registry_test.cpp
    render_capture_service_test.cpp
    aabb_test.cpp
    camera_utils_test.cpp
    render_profile_test.cpp
    texture_mipmap_test.cpp
    temporal_reprojection_test.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/material/material_system.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/material/material_asset_resolver.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/prepared_render_asset_catalog.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/render_camera.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/camera_utils.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/temporal_reprojection.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/submitted_transform_history.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/render_graph/render_graph_observation.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/render_profile.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/render_world/render_world.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/render_source_registry.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/light/light_source_registry.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/camera_source_registry.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/particle_source_registry.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/environment_source_registry.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/light/light_world.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/light/light_gpu_data.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/render_capture_service.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/render_world/frustum.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/render_world/scene_visibility.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/render_resource_resolver.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/render_world/scene_draw_list.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/passes/shadow_pass_utils.cpp
)

add_executable(RenderPipelineTest pipeline_compiler_test.cpp)
target_compile_definitions(RenderPipelineTest PRIVATE KPENGINE_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(RenderPipelineTest PRIVATE Render Resource KP::GoogleTest KP::NlohmannJson)
include(GoogleTest)
gtest_discover_tests(RenderPipelineTest PROPERTIES LABELS "render;asset;resource")

add_executable(PipelineWorkflowTest pipeline_workflow_test.cpp)
target_link_libraries(PipelineWorkflowTest PRIVATE RuntimePipelineWorkflow RuntimeRenderCommand KP::GoogleTest KP::NlohmannJson)
gtest_discover_tests(PipelineWorkflowTest PROPERTIES LABELS "render;asset;resource;command")

add_executable(RenderSubmissionContractTest
    render_submission_test.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/render_submission.cpp)
target_include_directories(RenderSubmissionContractTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine/runtime
    ${CMAKE_SOURCE_DIR}/engine/runtime/core
    ${CMAKE_SOURCE_DIR}/engine/runtime/graphics/backend)
target_link_libraries(RenderSubmissionContractTest PRIVATE KP::GoogleTest)
include(GoogleTest)
gtest_discover_tests(RenderSubmissionContractTest PROPERTIES LABELS "render")

add_executable(RenderGraphTest
    render_graph_test.cpp
    render_graph_compatibility_test.cpp
    render_graph_frame_test.cpp
    render_graph_bindings_test.cpp
    render_graph_executor_test.cpp
    render_graph_observation_test.cpp
)
target_include_directories(RenderGraphTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine/runtime
    ${CMAKE_SOURCE_DIR}/engine/runtime/core)
target_link_libraries(RenderGraphTest PRIVATE Render Resource KP::GoogleTest KP::NlohmannJson)
target_compile_definitions(RenderGraphTest PRIVATE KPENGINE_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
add_custom_command(TARGET RenderGraphTest POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/third_party/assimp/bin/assimp-vc143-mt.dll $<TARGET_FILE_DIR:RenderGraphTest>)
include(GoogleTest)
gtest_discover_tests(RenderGraphTest PROPERTIES LABELS "render")

# Compiles the executor without FrameContext so submission execution can be
# driven by a fake frame allocator and a rejecting command recorder.
add_executable(RenderSubmissionExecutionTest
    render_submission_execution_test.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/render_submission.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/render/render_submission_executor.cpp)
target_include_directories(RenderSubmissionExecutionTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine/runtime
    ${CMAKE_SOURCE_DIR}/engine/runtime/core
    ${CMAKE_SOURCE_DIR}/engine/runtime/graphics/backend)
target_link_libraries(RenderSubmissionExecutionTest PRIVATE KP::GoogleTest)
include(GoogleTest)
gtest_discover_tests(RenderSubmissionExecutionTest PROPERTIES LABELS "render")

target_include_directories(RenderPassScheduleTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine/runtime
    ${CMAKE_SOURCE_DIR}/engine/runtime/core
    ${CMAKE_SOURCE_DIR}/engine/runtime/graphics/backend
)

# Config propagates the generated global.h (project-root define) that
# config/path.h requires; material_asset_resolver.cpp compiles here too.
target_link_libraries(RenderPassScheduleTest PRIVATE Render Asset Resource Graphics ClusterGeometryProduct KP::GoogleTest Math Config)

add_custom_command(TARGET RenderPassScheduleTest POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/third_party/assimp/bin/assimp-vc143-mt.dll
        $<TARGET_FILE_DIR:RenderPassScheduleTest>
)

include(GoogleTest)
gtest_discover_tests(RenderPassScheduleTest PROPERTIES LABELS "render")

add_executable(RenderSystemTest
    shader_lab_metrics_test.cpp
    gi_inputs_test.cpp
    hierarchical_depth_test.cpp
    screen_space_gi_test.cpp
    screen_probe_gather_test.cpp
    world_irradiance_test.cpp
    area_shadow_test.cpp
    ray_tracing_scene_test.cpp
    temporal_irradiance_test.cpp
    clustered_lighting_test.cpp
    pipeline_activation_test.cpp
    render_public_header_compile.cpp
    render_system_test.cpp
    scene_draw_recorder_test.cpp
    fullscreen_pass_resources_test.cpp
    shadow_pass_test.cpp
)

target_include_directories(RenderSystemTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine/runtime
    ${CMAKE_SOURCE_DIR}/engine/runtime/core
    ${CMAKE_SOURCE_DIR}/engine/runtime/graphics/backend
    ${CMAKE_SOURCE_DIR}/engine/test  # support/fake_render_backend.h
)

target_link_libraries(RenderSystemTest PRIVATE Render KP::GoogleTest KP::NlohmannJson)

include(GoogleTest)
gtest_discover_tests(RenderSystemTest PROPERTIES LABELS "render")

add_executable(ShaderLabGpuTest shader_lab_gpu_test.cpp)
target_link_libraries(ShaderLabGpuTest PRIVATE Render Resource Graphics Window KP::GoogleTest KP::NlohmannJson)
copy_runtime_dependencies(ShaderLabGpuTest)
gtest_discover_tests(ShaderLabGpuTest NO_PRETTY_VALUES PROPERTIES
    LABELS "render" RUN_SERIAL TRUE TIMEOUT 90)

add_test(NAME ScreenProbeReconstructionMath
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tools/validation/realtime_gi/probe_reconstruction_test.py")
set_tests_properties(ScreenProbeReconstructionMath PROPERTIES LABELS "render")

add_executable(RenderSettingsTest
    render_settings_test.cpp
)
target_include_directories(RenderSettingsTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine/runtime
)
target_link_libraries(RenderSettingsTest PRIVATE RenderSettings KP::GoogleTest)
gtest_discover_tests(RenderSettingsTest PROPERTIES LABELS "render;settings")

add_executable(ClusterResidencyTest cluster_residency_test.cpp)
target_link_libraries(ClusterResidencyTest PRIVATE Render ClusterGeometry KP::GoogleTest)
add_custom_command(TARGET ClusterResidencyTest POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/third_party/assimp/bin/assimp-vc143-mt.dll $<TARGET_FILE_DIR:ClusterResidencyTest>)
gtest_discover_tests(ClusterResidencyTest PROPERTIES LABELS "render;cluster_geometry")
add_executable(ClusterGpuTest cluster_gpu_test.cpp)
target_link_libraries(ClusterGpuTest PRIVATE Render Resource ClusterGeometry KP::GoogleTest KP::Shaderc)
add_custom_command(TARGET ClusterGpuTest POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/third_party/assimp/bin/assimp-vc143-mt.dll $<TARGET_FILE_DIR:ClusterGpuTest>)
gtest_discover_tests(ClusterGpuTest PROPERTIES LABELS "render;cluster_geometry")
