set_source_files_properties(shader_lab/shader_lab.cpp PROPERTIES
    COMPILE_DEFINITIONS "KPENGINE_BUILD_CONFIGURATION=\"$<CONFIG>\"")

add_library(Render
shader_lab/shader_unit_cases.cpp
shader_lab/shader_lab.cpp
shader_lab/shader_lab_capture.cpp
shader_lab/shader_lab_metrics.cpp
shader_lab/render_capabilities.cpp
shader_lab/frozen_ao.cpp
render_system.cpp
pipeline_activation.cpp
render_system_pipeline.cpp
render_scene_coordinator.cpp
prepared_render_asset_catalog.cpp
deferred_renderer.cpp
passes/deferred_lighting_pass.cpp
passes/screen_space_ao_pass.cpp
passes/environment_bindings_owner.cpp
passes/tone_map_pass.cpp
passes/gi_compose_pass.cpp
passes/hierarchical_depth_pass.cpp
passes/screen_space_gi_pass.cpp
passes/temporal_irradiance_pass.cpp
gi/world_irradiance_cache.cpp
passes/world_irradiance_pass.cpp
passes/area_shadow_pass.cpp
gi/temporal_irradiance.cpp
gi/screen_probe_gather.cpp
passes/screen_probe_gather_pass.cpp
passes/temporal_aa_pass.cpp
passes/water_tank_pass.cpp
passes/transparent_pass.cpp
passes/particle_pass.cpp
passes/height_fog_pass.cpp
passes/capture_view_pass.cpp
passes/path_tracing_pass.cpp
passes/fullscreen_pass_resources.cpp
passes/scene_draw_recorder.cpp
passes/shadow_pass.cpp
passes/shadow_pass_utils.cpp
ray_tracing/ray_tracing_scene.cpp
render_capture_service.cpp
    render_source_registry.cpp
    camera_source_registry.cpp
    particle_source_registry.cpp
    environment_source_registry.cpp
light/light_source_registry.cpp
light/light_world.cpp
light/light_gpu_data.cpp
light/clustered_lighting.cpp
render_resource_resolver.cpp
cluster_geometry/compute_indirect_fixture.cpp
cluster_geometry/cluster_residency.cpp
cluster_geometry/cluster_gpu_selection.cpp
cluster_geometry/cluster_gpu_pipeline.cpp
material/material_system.cpp
material/material_asset_resolver.cpp
render_world/render_world.cpp
render_world/frustum.cpp
render_world/scene_visibility.cpp
render_world/scene_draw_list.cpp
render_world/scene_draw_list_builder.cpp
frame_context.cpp
render_submission.cpp
render_submission_executor.cpp
render_submission_frame_context.cpp
render_pass_declaration.cpp
render_target.cpp
renderer_frame_targets.cpp
render_camera.cpp
temporal_reprojection.cpp
submitted_transform_history.cpp
camera_utils.cpp
render_scene.cpp
render_profile.cpp
render_graph/render_graph.cpp
render_graph/pipeline_compiler.cpp
render_graph/pipeline_composition.cpp
render_graph/pipeline_impact.cpp
passes/tone_map_pipeline_contract.cpp
render_graph/render_graph_observation.cpp
render_graph/render_graph_inspection.cpp
render_graph/render_graph_frame.cpp
render_graph/render_graph_bindings.cpp
render_graph/render_graph_executor.cpp
)

target_include_directories(Render PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)

# Graphics PRIVATE: RenderSystem owns the API-neutral RenderBackend facade;
# scenes record through the common command-recorder contract.
target_link_libraries(Render PUBLIC Core Asset PRIVATE Physics Graphics ClusterGeometryProduct KP::NlohmannJson )

add_subdirectory(editor)
add_subdirectory(settings)

add_executable(KimPeanutPipeline pipeline_validate_main.cpp)
target_link_libraries(KimPeanutPipeline PRIVATE RuntimePipelineWorkflow Resource AssetRuntime KP::NlohmannJson)
add_custom_command(TARGET KimPeanutPipeline POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/third_party/assimp/bin/assimp-vc143-mt.dll
        $<TARGET_FILE_DIR:KimPeanutPipeline>)

add_subdirectory(command)
