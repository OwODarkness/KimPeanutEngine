#include <gtest/gtest.h>
#include <shaderc/shaderc.hpp>
#include <cstring>
#include "common/pipeline_validation.h"
#include "common/resource_binding.h"
#include "data/shader.h"

namespace
{
    using namespace kpengine;
    using namespace graphics;
    GraphicsCapabilities Capabilities()
    {
        GraphicsCapabilities caps;
        caps.compute = caps.indexed_multi_draw_indirect = caps.indirect_first_instance = true;
        caps.max_compute_group_count = {65535, 65535, 65535};
        caps.max_compute_group_size = {1024, 1024, 64};
        caps.max_compute_invocations = 1024;
        caps.max_storage_buffers_per_stage = 8;
        caps.max_draw_indirect_count = 2;
        return caps;
    }
    data::ShaderData Shader()
    {
        shaderc::Compiler compiler;
        shaderc::CompileOptions options;
        options.SetTargetEnvironment(shaderc_target_env_vulkan, shaderc_env_version_vulkan_1_2);
        options.SetTargetSpirv(shaderc_spirv_version_1_4);
        const auto result = compiler.CompileGlslToSpv(R"(
            #version 450
            layout(local_size_x=4, local_size_y=2) in;
            layout(set=0,binding=0,std430) readonly buffer Input { uint source[]; };
            layout(set=0,binding=1,std430) writeonly buffer Output { uint destination[]; };
            void main() { destination[gl_GlobalInvocationID.x] = source[gl_GlobalInvocationID.x]; }
        )", shaderc_compute_shader, "contract.comp", options);
        EXPECT_EQ(result.GetCompilationStatus(), shaderc_compilation_status_success) << result.GetErrorMessage();
        data::ShaderData shader;
        shader.stage = ShaderStage::SHADER_STAGE_COMPUTE;
        shader.api = GraphicsAPIType::GRAPHICS_API_VULKAN;
        const std::vector<uint32_t> words(result.cbegin(), result.cend());
        shader.byte_code.resize(words.size() * 4);
        std::memcpy(shader.byte_code.data(), words.data(), shader.byte_code.size());
        return shader;
    }
    ComputePipelineDesc Description(const data::ShaderData &shader)
    {
        return {&shader, {{{0,1,DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER,ShaderStage::SHADER_STAGE_COMPUTE,StorageBindingAccess::ReadOnly},
                          {1,1,DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER,ShaderStage::SHADER_STAGE_COMPUTE,StorageBindingAccess::WriteOnly}}}};
    }
}

TEST(ComputeIndirectContract, PreservesLegacyRolesAndRequiresDeclaredComposableUsages)
{
    BufferDesc desc{BufferRole::Storage, BufferUpdateMode::GpuOnly, 80};
    EXPECT_TRUE(ValidateBufferDesc(desc, {}));
    EXPECT_TRUE(SupportsBufferUsage(desc, BufferUsage::StorageRead));
    EXPECT_FALSE(SupportsBufferUsage(desc, BufferUsage::Indirect));
    StorageBufferBinding binding{0,0,{7,1},0,80,StorageBindingAccess::WriteOnly};
    EXPECT_FALSE(ValidateStorageBufferBinding(binding, desc, 16, 1024));
    desc.usages = BufferUsage::StorageWrite | BufferUsage::Indirect | BufferUsage::Index;
    EXPECT_TRUE(ValidateStorageBufferBinding(binding, desc, 16, 1024));
    binding.access = StorageBindingAccess::ReadOnly;
    EXPECT_FALSE(ValidateStorageBufferBinding(binding, desc, 16, 1024));
    binding.access = StorageBindingAccess::WriteOnly;
    binding.offset = 16;
    EXPECT_FALSE(ValidateStorageBufferBinding(binding, desc, 16, 1024));
    desc.usages = static_cast<BufferUsage>(32);
    EXPECT_FALSE(ValidateBufferDesc(desc, {}));
}

TEST(ComputeIndirectContract, ChecksArgumentAbiAlignmentZeroCountsAndOverflow)
{
    BufferDesc desc{BufferRole::Storage, BufferUpdateMode::GpuOnly, 80, BufferUsage::Indirect | BufferUsage::StorageWrite};
    EXPECT_TRUE(ValidateIndirectRange(desc, 0, 4, 20, 20));
    EXPECT_FALSE(ValidateIndirectRange(desc, 4, 4, 20, 20));
    EXPECT_FALSE(ValidateIndirectRange(desc, 2, 1, 20, 20));
    EXPECT_FALSE(ValidateIndirectRange(desc, 0, 2, 18, 20));
    EXPECT_FALSE(ValidateIndirectRange(desc, 0, UINT32_MAX, UINT32_MAX - 3, 20));
    EXPECT_TRUE(ValidateIndirectRange(desc, 80, 0, 20, 20));
    EXPECT_FALSE(ValidateIndirectRange(desc, 84, 0, 20, 20));
    EXPECT_FALSE(ValidateIndirectRange(desc, 80, 1, 12, 12));
    EXPECT_TRUE(ValidateIndirectRange(desc, 68, 1, 12, 12));
    IndexedIndirectArguments command{3, 1, 0, -1, 7};
    EXPECT_EQ(command.vertex_offset, -1);
}

TEST(ComputeIndirectContract, RequiresCompleteEffectiveCapabilitiesAndBoundsEmptyDispatches)
{
    auto caps = Capabilities();
    EXPECT_TRUE(caps.SupportsComputeIndirect());
    EXPECT_TRUE(caps.ValidDispatch({0,1,1}));
    EXPECT_FALSE(caps.ValidDispatch({0,65536,1}));
    caps.indirect_first_instance = false;
    EXPECT_FALSE(caps.SupportsComputeIndirect());
    EXPECT_FALSE(GraphicsCapabilities{}.ValidDispatch({0,0,0}));
    EXPECT_FALSE(GraphicsCapabilities{}.SupportsComputeIndirect());
}

TEST(ComputeIndirectContract, ReflectsStorageAccessAndFixedWorkgroupLimitsFromPreparedSpirv)
{
    auto shader = Shader();
    auto desc = Description(shader);
    auto caps = Capabilities();
    std::string error;
    ASSERT_TRUE(ValidateComputePipelineDesc(desc, caps, &error)) << error;
    caps.max_compute_invocations = 7;
    EXPECT_FALSE(ValidateComputePipelineDesc(desc, caps));
    caps = Capabilities(); caps.max_compute_group_size[0] = 3;
    EXPECT_FALSE(ValidateComputePipelineDesc(desc, caps));
    caps = Capabilities(); caps.max_storage_buffers_per_stage = 1;
    EXPECT_FALSE(ValidateComputePipelineDesc(desc, caps));
    caps = Capabilities();
    desc.descriptor_binding_descs[0][1].storage_access = StorageBindingAccess::ReadOnly;
    EXPECT_FALSE(ValidateComputePipelineDesc(desc, caps));
    desc = Description(shader); desc.descriptor_binding_descs[0][1].stage_flag = ShaderStage::SHADER_STAGE_FRAGMENT;
    EXPECT_FALSE(ValidateComputePipelineDesc(desc, caps));
    desc = Description(shader); desc.descriptor_binding_descs[0].pop_back();
    EXPECT_FALSE(ValidateComputePipelineDesc(desc, caps));
    desc = Description(shader); desc.descriptor_binding_descs[0].push_back(desc.descriptor_binding_descs[0][0]);
    EXPECT_FALSE(ValidateComputePipelineDesc(desc, caps));
    desc = Description(shader); shader.entry = "absent";
    EXPECT_FALSE(ValidateComputePipelineDesc(desc, caps));
    shader.entry = "main"; shader.byte_code.pop_back();
    EXPECT_FALSE(ValidateComputePipelineDesc(desc, caps));
}
