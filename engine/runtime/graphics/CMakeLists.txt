cmake_minimum_required(VERSION 3.5.0)

if(EMSCRIPTEN)
    set(_desktop OFF)
else()
    set(_desktop ON)
endif()
option(USE_OPENGL "Build the OpenGL backend" ${_desktop})
option(USE_VULKAN "Build the Vulkan backend" ${_desktop})
option(USE_WEBGL2 "Build the WebGL 2 backend" ${EMSCRIPTEN})
if((USE_WEBGL2 AND NOT EMSCRIPTEN) OR (EMSCRIPTEN AND (USE_OPENGL OR USE_VULKAN OR NOT USE_WEBGL2)))
    message(FATAL_ERROR "WebGL 2 requires a separate Emscripten build without desktop backends")
endif()

set(GRAPHICS_COMMON_SOURCES
    backend/backend_factory.cpp
    backend/common/buffer_types.cpp
    backend/common/bindless_texture.cpp
    backend/common/render_backend.cpp
    backend/common/render_target_validation.cpp
    backend/common/pipeline_validation.cpp
    backend/common/compute_pipeline_validation.cpp
)
if(NOT EMSCRIPTEN)
    list(APPEND GRAPHICS_COMMON_SOURCES
        backend/common/gpu_telemetry.cpp
        backend/common/texture_manager.cpp
        backend/common/sampler_manager.cpp
        backend/common/mesh_manager.cpp
    )
endif()

set(GRAPHICS_BACKEND_SOURCES)
if(USE_OPENGL)
    list(APPEND GRAPHICS_BACKEND_SOURCES
    backend/opengl/opengl_backend.cpp
    backend/opengl/opengl_command_recorder.cpp
    backend/opengl/opengl_render_target_readback.cpp
    backend/opengl/opengl_bindless_texture_table.cpp
    backend/opengl/opengl_texture.cpp
    backend/opengl/opengl_sampler.cpp
    backend/opengl/opengl_mesh.cpp
    backend/opengl/opengl_pipeline.cpp
    backend/opengl/opengl_pipeline_manager.cpp
    backend/opengl/opengl_descriptorset.cpp
    )
endif()

if(USE_VULKAN)
    list(APPEND GRAPHICS_BACKEND_SOURCES
    backend/vulkan/vulkan_backend.cpp
    backend/vulkan/vulkan_bindless_texture_table.cpp
    backend/vulkan/vulkan_device.cpp
    backend/vulkan/vulkan_swapchain.cpp
    backend/vulkan/vulkan_frame_context.cpp
    backend/vulkan/vulkan_command_recorder.cpp
    backend/vulkan/vulkan_render_target_manager.cpp
    backend/vulkan/vulkan_transient_target_pool.cpp
    backend/vulkan/vulkan_render_target_readback.cpp
    backend/vulkan/vulkan_editor_bridge.cpp
    backend/vulkan/vulkan_upload_context.cpp
    backend/vulkan/vulkan_texture.cpp
    backend/vulkan/vulkan_buffer_manager.cpp
    backend/vulkan/vulkan_memory_manager.cpp
    backend/vulkan/vulkan_memory_dedicated_allocator.cpp
    backend/vulkan/vulkan_memory_pool_allocator.cpp
    backend/vulkan/vulkan_pipeline_manager.cpp
    backend/vulkan/vulkan_descriptor_set_manager.cpp
    backend/vulkan/vulkan_image_memory_manager.cpp
    backend/vulkan/vulkan_sampler.cpp
    backend/vulkan/vulkan_mesh.cpp
    backend/vulkan/vulkan_acceleration_structure_owner.cpp
    )
endif()

if(USE_WEBGL2)
    list(APPEND GRAPHICS_BACKEND_SOURCES
        backend/webgl2/webgl2_backend.cpp
        backend/webgl2/webgl2_resources.cpp
        backend/webgl2/webgl2_pipeline.cpp
        backend/webgl2/webgl2_recorder.cpp)
elseif(NOT USE_OPENGL AND NOT USE_VULKAN)
    message(FATAL_ERROR "Graphics requires at least one backend")
endif()

add_library(Graphics STATIC
    ${GRAPHICS_COMMON_SOURCES}
    ${GRAPHICS_BACKEND_SOURCES}
)

target_include_directories(Graphics
    # Backend source files can include common/, vulkan/, and opengl/ directly.
    # Consumers receive no backend include root from this target.
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/backend
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tool/..
)

if(EMSCRIPTEN)
    target_link_libraries(Graphics PUBLIC Math)
    target_include_directories(Graphics PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/..)
else()
    target_link_libraries(Graphics PUBLIC Core PRIVATE Data Asset Platform KP::Glfw KP::Glad KP::Vulkan)
endif()

target_compile_definitions(Graphics PRIVATE
    KPENGINE_GRAPHICS_ENABLE_WEBGL2=$<BOOL:${USE_WEBGL2}>
    KPENGINE_GRAPHICS_ENABLE_OPENGL=$<BOOL:${USE_OPENGL}>
    KPENGINE_GRAPHICS_ENABLE_VULKAN=$<BOOL:${USE_VULKAN}>
)
