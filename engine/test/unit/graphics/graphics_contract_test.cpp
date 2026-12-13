#include <gtest/gtest.h>

#include <optional>
#include <array>
#include <cstdint>
#include <stdexcept>
#include <unordered_map>
#include <vector>

#include "base/handle.h"
#include "common/bindless_texture.h"
#include "common/buffer_types.h"
#include "common/graphics_capabilities.h"
#include "common/pipeline_validation.h"
#include "common/ray_tracing.h"
#include "common/render_target_validation.h"
#include "common/render_target_readback.h"
#include "data/shader.h"
#include "data/texture_mipmap.h"
#include "render/pipeline_cache_key.h"
#include "vulkan/vulkan_enum.h"
#include "vulkan/vulkan_memory_free_range_list.h"
#include "vulkan/vulkan_ray_tracing_validation.h"

namespace
{
    using kpengine::graphics::DescriptorBindingDesc;
    using kpengine::graphics::DescriptorType;
    using kpengine::graphics::PipelineDesc;
    using kpengine::graphics::ValidatePipelineDesc;
    using kpengine::graphics::VertexAttributionDesc;
    using kpengine::graphics::VertexBindingDesc;

    kpengine::data::ShaderData MakeOpenGlShader(ShaderStage stage)
    {
        kpengine::data::ShaderData shader{};
        shader.stage = stage;
        shader.api = kpengine::GraphicsAPIType::GRAPHICS_API_OPENGL;
        shader.source = "void main() {}";
        return shader;
    }

    PipelineDesc MakeValidOpenGlPipeline(kpengine::data::ShaderData &vertex,
                                         kpengine::data::ShaderData &fragment)
    {
        PipelineDesc desc{};
        desc.vert_shader = &vertex;
        desc.frag_shader = &fragment;
        desc.binding_descs = {VertexBindingDesc{0, 20, false}};
        desc.attri_descs = {VertexAttributionDesc{0, 0,
            kpengine::graphics::VertexFormat::VERTEX_FORMAT_THREE_FLOATS, 0}};
        desc.descriptor_binding_descs = {{DescriptorBindingDesc{0, 1,
            DescriptorType::DESCRIPTOR_TYPE_UNIFORM, ShaderStage::SHADER_STAGE_VERTEX}}};
        desc.color_attachment_formats = {TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB};
        desc.depth_attachment_format = TextureFormat::TEXTURE_FORMAT_D32;
        return desc;
    }

    struct TestTag {};
}

TEST(HandleSystem, RejectsForgedAndStaleHandles)
{
    kpengine::HandleSystem<kpengine::Handle<TestTag>> handles;
    const auto first = handles.Create();
    EXPECT_TRUE(handles.Destroy(first));
    EXPECT_EQ(handles.Get(first), KPENGINE_NULL_HANDLE);

    const kpengine::Handle<TestTag> forged{9999, 0};
    EXPECT_FALSE(handles.IsHandleValid(forged));
    EXPECT_EQ(handles.Get(forged), KPENGINE_NULL_HANDLE);
    EXPECT_FALSE(handles.Destroy(forged));
}

TEST(GraphicsFormats, Rg32fPreservesPrecisionFootprintAndTargetCompatibility)
{
    using namespace kpengine::graphics;
    constexpr auto format = TextureFormat::TEXTURE_FORMAT_RG32F;
    EXPECT_EQ(ConvertToVulkanTextureFormat(format), VK_FORMAT_R32G32_SFLOAT);
    EXPECT_EQ(ConvertFromVulkanTextureFormat(VK_FORMAT_R32G32_SFLOAT), format);
    EXPECT_EQ(kpengine::data::GetTextureMipByteCount(13, 7, format), 13u * 7u * 8u);
    RenderTargetDesc target; target.width = 13; target.height = 7;
    target.color_attachments.push_back({format});
    EXPECT_TRUE(ValidateRenderTargetDesc(target));
    PipelineDesc pipeline; pipeline.color_attachment_formats = {format};
    pipeline.depth_attachment_format = TextureFormat::TEXTURE_FORMAT_UNKNOW;
    EXPECT_TRUE(ValidateRenderTargetPipelineCompatibility(target, pipeline));
    pipeline.color_attachment_formats = {TextureFormat::TEXTURE_FORMAT_RGBA16F};
    EXPECT_FALSE(ValidateRenderTargetPipelineCompatibility(target, pipeline));
}

TEST(GraphicsCapabilities, DefaultsToThePortableBoundResourcePath)
{
    const kpengine::graphics::GraphicsCapabilities capabilities{};
    EXPECT_EQ(capabilities.max_sampled_textures_per_shader_stage, 0u);
    EXPECT_FALSE(capabilities.bindless_textures);
    EXPECT_EQ(capabilities.bindless_texture_table_capacity, 0u);
    EXPECT_FALSE(capabilities.SupportsBindlessTextures());
    EXPECT_FALSE(capabilities.SupportsTextureFormat(
        TextureFormat::TEXTURE_FORMAT_BC3_SRGB));

    kpengine::graphics::GraphicsCapabilities compressed{};
    compressed.bc3_srgb_textures = true;
    EXPECT_TRUE(compressed.SupportsTextureFormat(
        TextureFormat::TEXTURE_FORMAT_BC3_SRGB));
    EXPECT_FALSE(capabilities.SupportsRayQueryShadows());
    EXPECT_FALSE(capabilities.SupportsRayTracingPipeline());
}

TEST(GraphicsCapabilities, RequiresTheCompleteCommonAndBackendContract)
{
    kpengine::graphics::GraphicsCapabilities incomplete{};
    incomplete.acceleration_structures = true;
    incomplete.ray_query = true;
    EXPECT_FALSE(incomplete.SupportsRayQueryShadows());

    incomplete.ray_tracing_contract = true;
    EXPECT_TRUE(incomplete.SupportsRayQueryShadows());
    EXPECT_FALSE(incomplete.SupportsRayTracingPipeline());

    incomplete.ray_tracing_pipeline = true;
    incomplete.ray_tracing_storage_image = true;
    EXPECT_TRUE(incomplete.SupportsRayTracingPipeline());
}

TEST(RayTracingContract, ValidatesOpaqueResourcesAndDispatchDescriptors)
{
    using namespace kpengine::graphics;

    const BufferHandle vertex{1, 0};
    const BufferHandle index{2, 0};
    const RayTracingGeometryDesc geometry{vertex, 0, 12, 3, index, 0, 3,
                                          RayTracingIndexType::UInt32};
    EXPECT_TRUE(IsRayTracingGeometryDescValid(geometry));

    const RayTracingAccelerationStructureDesc blas{
        RayTracingAccelerationStructureType::BottomLevel, 1, 0, true};
    const RayTracingAccelerationStructureDesc tlas{
        RayTracingAccelerationStructureType::TopLevel, 0, 1, true};
    EXPECT_TRUE(IsRayTracingAccelerationStructureDescValid(blas));
    EXPECT_TRUE(IsRayTracingAccelerationStructureDescValid(tlas));
    EXPECT_FALSE(IsRayTracingAccelerationStructureDescValid(
        {RayTracingAccelerationStructureType::BottomLevel, 0, 1, false}));

    const AccelerationStructureHandle imported_blas{4, 2};
    const RayTracingInstanceDesc instance{imported_blas};
    EXPECT_TRUE(IsRayTracingInstanceDescValid(instance));

    const RayTracingBuildDesc build{AccelerationStructureHandle{6, 1},
                                    RayTracingBuildMode::Build, {&geometry, 1}, {}};
    EXPECT_TRUE(IsRayTracingBuildDescValid(build));
    EXPECT_FALSE(IsRayTracingBuildDescValid(
        {AccelerationStructureHandle{6, 1}, RayTracingBuildMode::Update, {}, {}}));

    kpengine::data::ShaderData ray_generation{};
    kpengine::data::ShaderData miss{};
    kpengine::data::ShaderData closest_hit{};
    const RayTracingPipelineDesc pipeline{
        &ray_generation, &miss, &closest_hit, 2, {}};
    EXPECT_TRUE(IsRayTracingPipelineDescValid(pipeline));

    const RayTracingDispatchDesc dispatch{
        RayTracingPipelineHandle{8, 1}, DescriptorSetHandle{9, 1}, 128, 64, 1};
    EXPECT_TRUE(IsRayTracingDispatchDescValid(dispatch));
    EXPECT_FALSE(IsRayTracingDispatchDescValid(
        {RayTracingPipelineHandle{}, DescriptorSetHandle{9, 1}, 128, 64, 1}));
}

TEST(RayTracingContract, KeepsASAndStorageBindingsOutOfRasterBindingVariant)
{
    using namespace kpengine::graphics;

    const RayTracingResourceBindingSetDesc resources{
        0,
        {RayTracingAccelerationStructureBinding{0, 0, AccelerationStructureHandle{3, 1}},
         RayTracingStorageTextureBinding{0, 1, TextureHandle{5, 0}}},
        true};
    ASSERT_EQ(resources.bindings.size(), 2U);
    EXPECT_TRUE(std::holds_alternative<RayTracingAccelerationStructureBinding>(
        resources.bindings[0]));
    EXPECT_TRUE(std::holds_alternative<RayTracingStorageTextureBinding>(
        resources.bindings[1]));
}

TEST(VulkanRayTracingValidation, ComputesAlignedShaderBindingTableRegions)
{
    using namespace kpengine::graphics::vulkan_detail;

    ShaderBindingTableLayout layout{};
    ASSERT_TRUE(TryComputeShaderBindingTableLayout(32, 32, 64, 4096, 3, layout));
    EXPECT_EQ(layout.stride, 64u);
    EXPECT_EQ(layout.region_size, 64u);
    EXPECT_EQ(layout.data_size, 192u);

    ASSERT_TRUE(TryComputeShaderBindingTableLayout(72, 32, 64, 4096, 3, layout));
    EXPECT_EQ(layout.stride, 128u);
    EXPECT_FALSE(TryComputeShaderBindingTableLayout(32, 32, 64, 63, 3, layout));
    EXPECT_FALSE(TryComputeShaderBindingTableLayout(0, 32, 64, 4096, 3, layout));
    EXPECT_FALSE(TryComputeShaderBindingTableLayout(32, 0, 64, 4096, 3, layout));
}

TEST(VulkanRayTracingValidation, VisibilityMissIndexSelectsSecondMissNotHitRecord)
{
    using namespace kpengine::graphics::vulkan_detail;
    for (const uint32_t miss_count : {1u, 2u})
    {
        ShaderBindingTableLayout layout{};
        ASSERT_TRUE(TryComputeShaderBindingTableLayout(32, 32, 64, 4096,
                                                       miss_count + 2, layout));
        ShaderBindingTableRegionLayout miss{}, hit{};
        ASSERT_TRUE(TryComputeShaderBindingTableRegion(layout, 1, miss_count, miss));
        ASSERT_TRUE(TryComputeShaderBindingTableRegion(layout, miss_count + 1, 1, hit));
        EXPECT_EQ(miss.stride, 64u);
        EXPECT_EQ(miss.offset + miss.size, hit.offset);
        if (miss_count == 2)
        {
            EXPECT_EQ(miss.offset + miss.stride, 128u);
            EXPECT_LT(miss.offset + miss.stride, hit.offset);
        }
        EXPECT_FALSE(TryComputeShaderBindingTableRegion(layout, miss_count + 2, 1, hit));
        EXPECT_FALSE(TryComputeShaderBindingTableRegion(layout, 1, UINT32_MAX, hit));
    }
}

TEST(VulkanRayTracingValidation, AlignsSbtAddressWithinPaddedAllocation)
{
    using namespace kpengine::graphics::vulkan_detail;

    uint64_t offset = 0;
    uint64_t address = 0;
    ASSERT_TRUE(TryAlignShaderBindingTableAddress(0x1003, 64, 192, 255,
                                                  offset, address));
    EXPECT_EQ(offset, 61u);
    EXPECT_EQ(address, 0x1040u);
    EXPECT_EQ(address % 64, 0u);
    EXPECT_FALSE(TryAlignShaderBindingTableAddress(0x1003, 64, 192, 252,
                                                   offset, address));
}

TEST(VulkanRayTracingValidation, BoundsTotalTraceInvocationCount)
{
    using kpengine::graphics::vulkan_detail::IsRayTracingDispatchWithinLimit;

    EXPECT_TRUE(IsRayTracingDispatchWithinLimit(1920, 1080, 1, 1u << 24));
    EXPECT_FALSE(IsRayTracingDispatchWithinLimit(1920, 1080, 1, 1u << 20));
    EXPECT_FALSE(IsRayTracingDispatchWithinLimit(UINT32_MAX, UINT32_MAX, UINT32_MAX,
                                                  UINT32_MAX));
    EXPECT_FALSE(IsRayTracingDispatchWithinLimit(1, 1, 1, 0));
}

TEST(VulkanRayTracingValidation, BoundsPipelineRecursionDepth)
{
    using kpengine::graphics::vulkan_detail::IsRayTracingRecursionDepthWithinLimit;

    EXPECT_TRUE(IsRayTracingRecursionDepthWithinLimit(1, 31));
    EXPECT_TRUE(IsRayTracingRecursionDepthWithinLimit(31, 31));
    EXPECT_FALSE(IsRayTracingRecursionDepthWithinLimit(32, 31));
    EXPECT_FALSE(IsRayTracingRecursionDepthWithinLimit(1, 0));
    EXPECT_FALSE(IsRayTracingRecursionDepthWithinLimit(0, 31));
}

TEST(VulkanSamplerContract, NoMipmapsUsesAValidNativeFilter)
{
    EXPECT_EQ(kpengine::graphics::ConvertToVulkanMipmapMode(
                  kpengine::graphics::SamplerMipmapMode::None),
              VK_SAMPLER_MIPMAP_MODE_NEAREST);
}

TEST(TextureFormatContract, DefinesBlockSizedMipPayloadsAndBackendMappings)
{
    EXPECT_TRUE(kpengine::data::IsTextureFormatBlockCompressed(
        TextureFormat::TEXTURE_FORMAT_BC3_SRGB));
    EXPECT_EQ(kpengine::data::TextureFormatBlockByteCount(
                  TextureFormat::TEXTURE_FORMAT_BC5_UNORM),
              16u);
    EXPECT_EQ(kpengine::data::GetTextureMipByteCount(
                  1, 1, TextureFormat::TEXTURE_FORMAT_BC4_UNORM),
              8u);
    EXPECT_EQ(kpengine::data::GetTextureMipByteCount(
                  5, 5, TextureFormat::TEXTURE_FORMAT_BC3_SRGB),
              64u);

    EXPECT_EQ(kpengine::graphics::ConvertToVulkanTextureFormat(
                  TextureFormat::TEXTURE_FORMAT_BC5_UNORM),
              VK_FORMAT_BC5_UNORM_BLOCK);
}

TEST(TextureFormatContract, SizesSingleChannelR8Payloads)
{
    // A single-channel mask is one byte per element. R8 previously fell through
    // to zero bytes per pixel, which made the validator demand empty pixels and
    // so rejected every R8 texture that carried a payload.
    EXPECT_EQ(kpengine::data::GetTextureMipByteCount(
                  8, 4, TextureFormat::TEXTURE_FORMAT_R8_UNORM),
              32u);
    EXPECT_EQ(kpengine::data::GetTextureMipByteCount(
                  8, 4, TextureFormat::TEXTURE_FORMAT_R8_SRGB),
              32u);
    EXPECT_EQ(kpengine::data::GetTextureMipByteCount(
                  0, 4, TextureFormat::TEXTURE_FORMAT_R8_UNORM),
              0u);

    kpengine::data::TextureData payload{};
    payload.width = 8;
    payload.height = 4;
    payload.format = TextureFormat::TEXTURE_FORMAT_R8_UNORM;
    payload.pixels.assign(32u, 0xFFu);
    EXPECT_TRUE(kpengine::data::IsTextureMipChainValid(payload));

    payload.pixels.pop_back();
    EXPECT_FALSE(kpengine::data::IsTextureMipChainValid(payload));
}

TEST(TextureFormatContract, ValidatesAnR8MipChainAgainstTheNewStride)
{
    kpengine::data::TextureData chained{};
    chained.width = 4;
    chained.height = 4;
    chained.format = TextureFormat::TEXTURE_FORMAT_R8_UNORM;
    chained.pixels.assign(16u, 1u);
    chained.mip_subresources.push_back(
        kpengine::data::TextureMipSubresource{2u, 2u, std::vector<uint8_t>(4u, 1u)});
    EXPECT_TRUE(kpengine::data::IsTextureMipChainValid(chained));

    chained.mip_subresources.front().pixels.assign(5u, 1u);
    EXPECT_FALSE(kpengine::data::IsTextureMipChainValid(chained));
}

TEST(TextureFormatContract, LeavesAllocationOnlyR8ToTheTextureManagerGuard)
{
    // A render target supplies dimensions without a CPU payload. That case is
    // accepted by TextureManager::CreateTexture before this validation runs, so
    // the validator itself must keep rejecting an empty R8 payload -- it is not
    // the thing that makes allocation-only textures legal.
    kpengine::data::TextureData allocation_only{};
    allocation_only.width = 8;
    allocation_only.height = 4;
    allocation_only.format = TextureFormat::TEXTURE_FORMAT_R8_UNORM;

    EXPECT_FALSE(kpengine::data::IsTextureMipChainValid(allocation_only));
}

TEST(RenderTargetReadbackContract, ValidatesOwnedRgba8Output)
{
    kpengine::graphics::CapturedImage image{};
    image.width = 2;
    image.height = 1;
    image.rgba8_pixels = {1, 2, 3, 4, 5, 6, 7, 8};
    EXPECT_EQ(image.ExpectedByteCount(), 8u);
    EXPECT_TRUE(image.IsValid());

    image.rgba8_pixels.pop_back();
    EXPECT_FALSE(image.IsValid());
}

TEST(RenderTargetReadbackContract, RequiresTheSelectedStoredPlaneAndSingleSample)
{
    using namespace kpengine::graphics;
    RenderTargetDesc desc{};
    desc.width = 9;
    desc.height = 7;
    desc.color_attachments = {{TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM},
                              {TextureFormat::TEXTURE_FORMAT_RGBA16F},
                              {TextureFormat::TEXTURE_FORMAT_R8_UNORM}};
    desc.depth.emplace();
    RenderTargetReadbackRequest request{{0, 1}, 42};
    EXPECT_TRUE(request.Matches(desc));
    request.color_attachment = 1;
    EXPECT_FALSE(request.Matches(desc));
    request.plane = ReadbackPlane::Rgba16F;
    EXPECT_TRUE(request.Matches(desc));
    request.color_attachment = 3;
    EXPECT_FALSE(request.Matches(desc));
    request.color_attachment = 2;
    request.plane = ReadbackPlane::R8;
    EXPECT_TRUE(request.Matches(desc));
    desc.color_attachments[2].store_op = RenderTargetStoreOp::DontCare;
    EXPECT_FALSE(request.Matches(desc));
    request.plane = ReadbackPlane::Depth32F;
    EXPECT_FALSE(request.IsValid());
    request.color_attachment = 0;
    EXPECT_FALSE(request.Matches(desc));
    desc.depth->shader_readable = true;
    EXPECT_TRUE(request.Matches(desc));
    desc.sample_count = 4;
    EXPECT_FALSE(request.Matches(desc));
    desc.sample_count = 1;
    desc.depth->format = TextureFormat::TEXTURE_FORMAT_D24S8;
    EXPECT_FALSE(request.Matches(desc));
    request.plane = ReadbackPlane::Rgba16F;
    request.color_attachment = 1;
    desc.width = desc.height = 8192;
    EXPECT_FALSE(request.Matches(desc));
}

TEST(RenderTargetReadbackContract, NativePlanesAreTightlyPackedAndDistinctFromScreenshots)
{
    using namespace kpengine::graphics;
    EXPECT_EQ(ReadbackByteCount(9, 7, ReadbackPlane::R8), 63u);
    EXPECT_EQ(ReadbackByteCount(9, 7, ReadbackPlane::Depth32F), 252u);
    EXPECT_EQ(ReadbackByteCount(9, 7, ReadbackPlane::Rgba16F), 504u);
    EXPECT_EQ(ReadbackByteCount(UINT32_MAX, UINT32_MAX, ReadbackPlane::Rgba16F), 0u);
    EXPECT_EQ(ReadbackByteCount(1, 1, static_cast<ReadbackPlane>(255)), 0u);
    RenderTargetReadbackResult result{};
    result.status = RenderTargetReadbackStatus::Captured;
    auto &image = result.image;
    image.width = 9;
    image.height = 7;
    image.plane = ReadbackPlane::Rgba16F;
    image.rgba8_pixels.resize(504);
    EXPECT_FALSE(result.IsSuccess());
    image.native_pixels.swap(image.rgba8_pixels);
    EXPECT_TRUE(result.IsSuccess());
    image.native_pixels.pop_back();
    EXPECT_FALSE(result.IsSuccess());
}

TEST(RenderTargetReadbackContract, RejectsInvalidTargetsAndTerminalTransitions)
{
    const kpengine::graphics::RenderTargetReadbackRequest invalid_request{};
    EXPECT_FALSE(invalid_request.IsValid());

    using State = kpengine::graphics::RenderTargetReadbackState;
    EXPECT_TRUE(kpengine::graphics::IsRenderTargetReadbackTransitionValid(
        State::Queued, State::Submitted));
    EXPECT_TRUE(kpengine::graphics::IsRenderTargetReadbackTransitionValid(
        State::Submitted, State::Completed));
    EXPECT_FALSE(kpengine::graphics::IsRenderTargetReadbackTransitionValid(
        State::Queued, State::Completed));
    EXPECT_FALSE(kpengine::graphics::IsRenderTargetReadbackTransitionValid(
        State::Completed, State::Cancelled));
}

TEST(BindlessTextureContract, DefinesAStableSampledTextureTableAbi)
{
    using kpengine::graphics::BindlessTextureTableLayout;
    using kpengine::graphics::GraphicsCapabilities;

    EXPECT_EQ(BindlessTextureTableLayout::shader_abi_version, 1u);
    EXPECT_EQ(BindlessTextureTableLayout::descriptor_set, 1u);
    EXPECT_EQ(BindlessTextureTableLayout::descriptor_binding, 0u);
    EXPECT_TRUE(kpengine::graphics::IsBindlessTextureTableCapacityValid(1));
    EXPECT_TRUE(kpengine::graphics::IsBindlessTextureTableCapacityValid(
        BindlessTextureTableLayout::max_capacity));
    EXPECT_FALSE(kpengine::graphics::IsBindlessTextureTableCapacityValid(0));
    EXPECT_FALSE(kpengine::graphics::IsBindlessTextureTableCapacityValid(
        BindlessTextureTableLayout::max_capacity + 1));

    const GraphicsCapabilities incomplete{0, true, 0};
    const GraphicsCapabilities ready{0, true, 64};
    EXPECT_FALSE(incomplete.SupportsBindlessTextures());
    EXPECT_TRUE(ready.SupportsBindlessTextures());
}

TEST(BindlessTextureContract, UsesTheCommonGenerationalHandleRepresentation)
{
    const kpengine::graphics::BindlessTextureHandle invalid{};
    const kpengine::graphics::BindlessTextureHandle slot{7, 3};

    EXPECT_FALSE(invalid.IsValid());
    EXPECT_TRUE(slot.IsValid());
    EXPECT_EQ(slot.id, 7u);
    EXPECT_EQ(slot.generation, 3u);
}

TEST(BindlessTextureSlotAllocator, DefersReleasedSlotReuseUntilSubmissionCompletes)
{
    kpengine::graphics::BindlessTextureSlotAllocator allocator{2};
    const auto first = allocator.Allocate();
    const auto second = allocator.Allocate();
    EXPECT_TRUE(first.IsValid());
    EXPECT_TRUE(second.IsValid());
    EXPECT_FALSE(allocator.Allocate().IsValid());
    EXPECT_EQ(allocator.GetTelemetry().allocation_failures, 1u);

    EXPECT_TRUE(allocator.Release(first, 5));
    EXPECT_FALSE(allocator.IsAllocated(first));
    EXPECT_FALSE(allocator.Release(first, 5));
    EXPECT_EQ(allocator.GetTelemetry().retired_slots, 1u);
    EXPECT_FALSE(allocator.Allocate().IsValid());

    allocator.CollectCompleted(4);
    EXPECT_FALSE(allocator.Allocate().IsValid());
    allocator.CollectCompleted(5);

    const auto reused = allocator.Allocate();
    EXPECT_EQ(reused.id, first.id);
    EXPECT_NE(reused.generation, first.generation);
    EXPECT_TRUE(allocator.IsAllocated(reused));
    EXPECT_EQ(allocator.GetTelemetry().retired_slots, 0u);
}

TEST(BindlessTextureSlotAllocator, RejectsInvalidCapacity)
{
    kpengine::graphics::BindlessTextureSlotAllocator allocator{
        kpengine::graphics::BindlessTextureTableLayout::max_capacity + 1};

    EXPECT_FALSE(allocator.Allocate().IsValid());
    EXPECT_EQ(allocator.GetTelemetry().capacity, 0u);
}

TEST(PipelineValidation, AcceptsCompleteOpenGlDescription)
{
    kpengine::data::ShaderData vertex = MakeOpenGlShader(ShaderStage::SHADER_STAGE_VERTEX);
    kpengine::data::ShaderData fragment = MakeOpenGlShader(ShaderStage::SHADER_STAGE_FRAGMENT);
    const PipelineDesc desc = MakeValidOpenGlPipeline(vertex, fragment);
    EXPECT_TRUE(ValidatePipelineDesc(desc, kpengine::GraphicsAPIType::GRAPHICS_API_OPENGL));
}

TEST(BufferContract, ValidatesStreamingBufferRules)
{
    using namespace kpengine::graphics;
    const BufferDesc immutable{BufferRole::Vertex, BufferUpdateMode::Immutable, 32};
    const std::array<std::byte, 4> initial{};
    const std::array<std::byte, 64> oversized{};
    EXPECT_TRUE(ValidateBufferDesc(immutable, initial));
    EXPECT_FALSE(ValidateBufferDesc(immutable, oversized));

    const BufferDesc per_frame{BufferRole::Vertex, BufferUpdateMode::PerFrame, 32};
    EXPECT_TRUE(ValidateBufferDesc(per_frame, {}));
    EXPECT_FALSE(ValidateBufferDesc(per_frame, initial));
    EXPECT_FALSE(ValidateBufferDesc({BufferRole::Vertex, BufferUpdateMode::Immutable, 0},
                                    {}));
}

TEST(BufferContract, ValidatesTwoStreamsIndexTypeAndOffsets)
{
    using namespace kpengine::graphics;
    const BufferHandle positions{1, 0};
    const BufferHandle uvs{2, 0};
    const BufferHandle indices{3, 0};
    const std::unordered_map<BufferHandle, BufferDesc> descriptions{
        {positions, {BufferRole::Vertex, BufferUpdateMode::PerFrame, 48}},
        {uvs, {BufferRole::Vertex, BufferUpdateMode::Immutable, 32}},
        {indices, {BufferRole::Index, BufferUpdateMode::Immutable, 12}},
    };
    const BufferDescLookup lookup = [&descriptions](BufferHandle handle)
    {
        const auto it = descriptions.find(handle);
        return it == descriptions.end() ? std::optional<BufferDesc>{}
                                         : std::optional<BufferDesc>{it->second};
    };
    const std::vector<VertexBindingDesc> bindings{{0, 12, false}, {1, 8, false}};
    GeometryView geometry{{{0, positions, 0}, {1, uvs, 0}}, {indices, 2, IndexElementType::UInt16}};
    EXPECT_TRUE(ValidateGeometryView(geometry, bindings, lookup));

    geometry.vertices[1].binding = 0;
    EXPECT_FALSE(ValidateGeometryView(geometry, bindings, lookup));
    geometry.vertices[1].binding = 1;
    geometry.indices.offset = 1;
    EXPECT_FALSE(ValidateGeometryView(geometry, bindings, lookup));
    geometry.indices.offset = 2;
    geometry.indices.buffer = positions;
    EXPECT_FALSE(ValidateGeometryView(geometry, bindings, lookup));
}

TEST(BufferContract, ValidationReportsUnwrittenSlotsAndMayPropagateLookupErrors)
{
    using namespace kpengine::graphics;
    const BufferHandle positions{1, 0};
    const BufferHandle indices{2, 0};
    const std::vector<VertexBindingDesc> bindings{{0, 12, false}};
    GeometryView geometry{{{0, positions, 0}}, {indices, 0, IndexElementType::UInt16}};

    bool written = false;
    const BufferDescLookup slot_lookup = [&written, positions, indices](BufferHandle handle)
        -> std::optional<BufferDesc>
    {
        if (handle == positions && !written)
        {
            return std::optional<BufferDesc>{};
        }
        if (handle == positions)
        {
            return std::optional<BufferDesc>{
                BufferDesc{BufferRole::Vertex, BufferUpdateMode::PerFrame, 32}};
        }
        if (handle == indices)
        {
            return std::optional<BufferDesc>{
                BufferDesc{BufferRole::Index, BufferUpdateMode::Immutable, 8}};
        }
        return std::optional<BufferDesc>{};
    };
    EXPECT_FALSE(ValidateGeometryView(geometry, bindings, slot_lookup));
    written = true;
    EXPECT_TRUE(ValidateGeometryView(geometry, bindings, slot_lookup));

    const BufferDescLookup throwing_lookup = [](BufferHandle) -> std::optional<BufferDesc>
    {
        throw std::runtime_error("lookup failure");
    };
    EXPECT_FALSE(noexcept(ValidateGeometryView(geometry, bindings, throwing_lookup)));
    EXPECT_THROW(ValidateGeometryView(geometry, bindings, throwing_lookup), std::runtime_error);
}

TEST(RenderTargetValidation, ValidatesTargetDescriptions)
{
    using kpengine::graphics::RenderTargetColorAttachment;
    using kpengine::graphics::RenderTargetDepthAttachment;
    using kpengine::graphics::RenderTargetDesc;
    using kpengine::graphics::ValidateRenderTargetDesc;

    RenderTargetDesc full{};
    full.width = 1024;
    full.height = 768;
    full.color_attachments = {
        {RenderTargetColorAttachment{}},
        {RenderTargetColorAttachment{TextureFormat::TEXTURE_FORMAT_RGBA16F}}};
    full.depth = RenderTargetDepthAttachment{};
    EXPECT_TRUE(ValidateRenderTargetDesc(full));

    RenderTargetDesc depth_only{};
    depth_only.width = 512;
    depth_only.height = 512;
    depth_only.depth = RenderTargetDepthAttachment{};
    EXPECT_TRUE(ValidateRenderTargetDesc(depth_only));

    RenderTargetDesc color_only{};
    color_only.width = 64;
    color_only.height = 64;
    color_only.color_attachments = {{RenderTargetColorAttachment{}}};
    EXPECT_TRUE(ValidateRenderTargetDesc(color_only));

    RenderTargetDesc empty{};
    EXPECT_FALSE(ValidateRenderTargetDesc(empty));

    RenderTargetDesc zero_extent{};
    zero_extent.width = 0;
    zero_extent.height = 64;
    zero_extent.color_attachments = {{RenderTargetColorAttachment{}}};
    EXPECT_FALSE(ValidateRenderTargetDesc(zero_extent));

    RenderTargetDesc unknown_format{};
    unknown_format.width = 64;
    unknown_format.height = 64;
    unknown_format.color_attachments = {
        {RenderTargetColorAttachment{TextureFormat::TEXTURE_FORMAT_UNKNOW}}};
    EXPECT_FALSE(ValidateRenderTargetDesc(unknown_format));

    RenderTargetDesc bad_samples{};
    bad_samples.width = 64;
    bad_samples.height = 64;
    bad_samples.sample_count = 3;
    bad_samples.color_attachments = {{RenderTargetColorAttachment{}}};
    EXPECT_FALSE(ValidateRenderTargetDesc(bad_samples));

    bad_samples.sample_count = 4;
    EXPECT_FALSE(ValidateRenderTargetDesc(bad_samples));
}

TEST(RenderTargetValidation, ValidatesPipelineTargetCompatibility)
{
    using kpengine::graphics::RenderTargetColorAttachment;
    using kpengine::graphics::RenderTargetDepthAttachment;
    using kpengine::graphics::RenderTargetDesc;
    using kpengine::graphics::ValidateRenderTargetPipelineCompatibility;

    kpengine::data::ShaderData vertex = MakeOpenGlShader(ShaderStage::SHADER_STAGE_VERTEX);
    kpengine::data::ShaderData fragment = MakeOpenGlShader(ShaderStage::SHADER_STAGE_FRAGMENT);
    const PipelineDesc pipeline = MakeValidOpenGlPipeline(vertex, fragment);

    RenderTargetDesc target{};
    target.width = 1024;
    target.height = 768;
    target.color_attachments = {{RenderTargetColorAttachment{}}};
    target.depth = RenderTargetDepthAttachment{};
    EXPECT_TRUE(ValidateRenderTargetPipelineCompatibility(target, pipeline));

    RenderTargetDesc two_color = target;
    two_color.color_attachments.push_back(
        RenderTargetColorAttachment{TextureFormat::TEXTURE_FORMAT_RGBA16F});
    EXPECT_FALSE(ValidateRenderTargetPipelineCompatibility(two_color, pipeline));

    RenderTargetDesc wrong_color = target;
    wrong_color.color_attachments[0].format = TextureFormat::TEXTURE_FORMAT_RGBA16F;
    EXPECT_FALSE(ValidateRenderTargetPipelineCompatibility(wrong_color, pipeline));

    RenderTargetDesc no_depth = target;
    no_depth.depth.reset();
    EXPECT_FALSE(ValidateRenderTargetPipelineCompatibility(no_depth, pipeline));

    RenderTargetDesc wrong_depth = target;
    wrong_depth.depth->format = TextureFormat::TEXTURE_FORMAT_D24S8;
    EXPECT_FALSE(ValidateRenderTargetPipelineCompatibility(wrong_depth, pipeline));

    RenderTargetDesc depth_only{};
    depth_only.width = 512;
    depth_only.height = 512;
    depth_only.depth = RenderTargetDepthAttachment{};
    PipelineDesc depth_only_pipeline = MakeValidOpenGlPipeline(vertex, fragment);
    depth_only_pipeline.color_attachment_formats.clear();
    EXPECT_TRUE(ValidateRenderTargetPipelineCompatibility(depth_only, depth_only_pipeline));

    RenderTargetDesc msaa = target;
    msaa.sample_count = 4;
    EXPECT_FALSE(ValidateRenderTargetPipelineCompatibility(msaa, pipeline));
}

TEST(PipelineValidation, WebGL2RequiresTargetedEsSourceAndRasterStages)
{
    constexpr auto api = kpengine::GraphicsAPIType::GRAPHICS_API_WEBGL2;
    auto vertex = MakeOpenGlShader(ShaderStage::SHADER_STAGE_VERTEX);
    auto fragment = MakeOpenGlShader(ShaderStage::SHADER_STAGE_FRAGMENT);
    auto desc = MakeValidOpenGlPipeline(vertex, fragment);
    EXPECT_FALSE(ValidatePipelineDesc(desc, api));
    vertex.api = fragment.api = api;
    EXPECT_FALSE(ValidatePipelineDesc(desc, api));
    vertex.source = fragment.source = "#version 300 es\nvoid main() {}";
    EXPECT_TRUE(ValidatePipelineDesc(desc, api));
    fragment.byte_code.push_back(1);
    EXPECT_FALSE(ValidatePipelineDesc(desc, api));
    fragment.byte_code.clear();
    desc.geom_shader = &vertex;
    EXPECT_FALSE(ValidatePipelineDesc(desc, api));
}

TEST(GraphicsCapabilities, RestrictedRasterFormatsRejectImplicitDesktopDefaults)
{
    kpengine::graphics::GraphicsCapabilities caps;
    caps.rgba8_d24s8_only = true;
    EXPECT_TRUE(caps.SupportsTextureFormat(TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM));
    EXPECT_TRUE(caps.SupportsTextureFormat(TextureFormat::TEXTURE_FORMAT_D24S8));
    EXPECT_FALSE(caps.SupportsTextureFormat(TextureFormat::TEXTURE_FORMAT_RGBA16F));
    EXPECT_FALSE(caps.SupportsTextureFormat(TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB));
    EXPECT_FALSE(caps.SupportsComputeIndirect());
}

TEST(GraphicsCapabilities, DistinguishesSamplingFromColorAttachmentSupport)
{
    using Format = TextureFormat;
    kpengine::graphics::GraphicsCapabilities caps;
    caps.sampled_format_mask = caps.TextureFormatBit(Format::TEXTURE_FORMAT_RGBA8_UNORM) |
                               caps.TextureFormatBit(Format::TEXTURE_FORMAT_RGBA16F);
    caps.render_target_format_mask = caps.TextureFormatBit(Format::TEXTURE_FORMAT_RGBA8_UNORM);
    EXPECT_TRUE(caps.SupportsTextureFormat(Format::TEXTURE_FORMAT_RGBA16F));
    EXPECT_FALSE(caps.SupportsRenderTargetFormat(Format::TEXTURE_FORMAT_RGBA16F));
    EXPECT_TRUE(caps.SupportsRenderTargetFormat(Format::TEXTURE_FORMAT_RGBA8_UNORM));
    EXPECT_FALSE(caps.SupportsTextureFormat(Format::TEXTURE_FORMAT_BC3_UNORM));
}

TEST(PipelineValidation, AcceptsDepthOnlyAndColorOnlyAttachmentLayouts)
{
    kpengine::data::ShaderData vertex = MakeOpenGlShader(ShaderStage::SHADER_STAGE_VERTEX);
    kpengine::data::ShaderData fragment = MakeOpenGlShader(ShaderStage::SHADER_STAGE_FRAGMENT);
    PipelineDesc desc = MakeValidOpenGlPipeline(vertex, fragment);

    desc.color_attachment_formats.clear();
    EXPECT_TRUE(ValidatePipelineDesc(desc, kpengine::GraphicsAPIType::GRAPHICS_API_OPENGL));

    desc.color_attachment_formats = {TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB};
    desc.depth_attachment_format = TextureFormat::TEXTURE_FORMAT_UNKNOW;
    EXPECT_TRUE(ValidatePipelineDesc(desc, kpengine::GraphicsAPIType::GRAPHICS_API_OPENGL));

    desc.color_attachment_formats.clear();
    EXPECT_FALSE(ValidatePipelineDesc(desc, kpengine::GraphicsAPIType::GRAPHICS_API_OPENGL));
}

TEST(PipelineValidation, RejectsMissingArtifactAndInvalidBindings)
{
    kpengine::data::ShaderData vertex = MakeOpenGlShader(ShaderStage::SHADER_STAGE_VERTEX);
    kpengine::data::ShaderData fragment = MakeOpenGlShader(ShaderStage::SHADER_STAGE_FRAGMENT);
    PipelineDesc desc = MakeValidOpenGlPipeline(vertex, fragment);

    fragment.source.clear();
    EXPECT_FALSE(ValidatePipelineDesc(desc, kpengine::GraphicsAPIType::GRAPHICS_API_OPENGL));

    fragment.source = "void main() {}";
    desc.binding_descs.push_back(VertexBindingDesc{0, 20, false});
    EXPECT_FALSE(ValidatePipelineDesc(desc, kpengine::GraphicsAPIType::GRAPHICS_API_OPENGL));
}

TEST(PipelineCacheKey, DistinguishesProgramApiAndRenderState)
{
    const kpengine::render::PipelineCacheKey baseline{
        42, kpengine::GraphicsAPIType::GRAPHICS_API_VULKAN, 7};
    const kpengine::render::PipelineCacheKey same{
        42, kpengine::GraphicsAPIType::GRAPHICS_API_VULKAN, 7};
    const kpengine::render::PipelineCacheKey different_api{
        42, kpengine::GraphicsAPIType::GRAPHICS_API_OPENGL, 7};
    const kpengine::render::PipelineCacheKey different_state{
        42, kpengine::GraphicsAPIType::GRAPHICS_API_VULKAN, 8};

    EXPECT_EQ(baseline, same);
    EXPECT_FALSE(baseline == different_api);
    EXPECT_FALSE(baseline == different_state);
    EXPECT_EQ(kpengine::render::PipelineCacheKeyHash{}(baseline),
              kpengine::render::PipelineCacheKeyHash{}(same));
}

TEST(VulkanMemoryFreeRangeList, ReusesMergedRangesWithAlignment)
{
    kpengine::graphics::VulkanMemoryFreeRangeList ranges;
    ranges.Reset(1024);
    const auto first = ranges.Allocate(128, 64);
    const auto second = ranges.Allocate(128, 64);
    ASSERT_TRUE(first.has_value());
    ASSERT_TRUE(second.has_value());
    EXPECT_EQ(*first, 0u);
    EXPECT_EQ(*second, 128u);

    ranges.Free(*first, 128);
    ranges.Free(*second, 128);
    ASSERT_EQ(ranges.Ranges().size(), 1u);
    EXPECT_EQ(ranges.Ranges().front().offset, 0u);
    EXPECT_EQ(ranges.Ranges().front().size, 1024u);

    const auto merged = ranges.Allocate(256, 256);
    ASSERT_TRUE(merged.has_value());
    EXPECT_EQ(*merged, 0u);
}

TEST(GraphicsContractTest, ReadOnlyStorageBindingValidatesRoleRangeAlignmentAndCapacity)
{
    using namespace kpengine::graphics;
    const BufferDesc storage{BufferRole::Storage, BufferUpdateMode::PerFrame, 4096};
    StorageBufferBinding binding{0, 4, {1, 1}, 256, 1024};
    EXPECT_TRUE(ValidateBufferDesc(storage, {}));
    EXPECT_TRUE(ValidateStorageBufferBinding(binding, storage, 256, 2048));
    binding.offset = 1;
    EXPECT_FALSE(ValidateStorageBufferBinding(binding, storage, 256, 2048));
    binding.offset = 4096;
    EXPECT_FALSE(ValidateStorageBufferBinding(binding, storage, 256, 2048));
    binding.offset = SIZE_MAX;
    EXPECT_FALSE(ValidateStorageBufferBinding(binding, storage, 1, SIZE_MAX));
    binding.offset = 0;
    EXPECT_FALSE(ValidateStorageBufferBinding(binding, storage, 1, 512));
    EXPECT_FALSE(ValidateStorageBufferBinding(binding, {BufferRole::Vertex, BufferUpdateMode::PerFrame, 4096}, 1, 2048));
    binding.range = 0;
    EXPECT_FALSE(ValidateStorageBufferBinding(binding, storage, 1, 2048));
}
