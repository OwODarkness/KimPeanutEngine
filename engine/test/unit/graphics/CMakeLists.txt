add_executable(
    GraphicsContractTest
    graphics_contract_test.cpp
    compute_indirect_contract_test.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/graphics/backend/common/buffer_types.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/graphics/backend/common/bindless_texture.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/graphics/backend/common/render_target_validation.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/graphics/backend/common/pipeline_validation.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/graphics/backend/common/compute_pipeline_validation.cpp
    ${CMAKE_SOURCE_DIR}/engine/runtime/core/data/texture_mipmap.cpp
)

target_include_directories(GraphicsContractTest PRIVATE
    ${CMAKE_SOURCE_DIR}/engine
    ${CMAKE_SOURCE_DIR}/engine/runtime
    ${CMAKE_SOURCE_DIR}/engine/runtime/core
    ${CMAKE_SOURCE_DIR}/engine/runtime/graphics/backend
)

target_link_libraries(GraphicsContractTest PRIVATE
    KP::GoogleTest
    KP::Vulkan
    KP::Shaderc
)

include(GoogleTest)
gtest_discover_tests(GraphicsContractTest PROPERTIES LABELS "graphics")
