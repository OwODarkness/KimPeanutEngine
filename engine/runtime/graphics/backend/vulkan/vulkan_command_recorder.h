#ifndef KPENGINE_RUNTIME_GRAPHICS_VULKAN_COMMAND_RECORDER_H
#define KPENGINE_RUNTIME_GRAPHICS_VULKAN_COMMAND_RECORDER_H

#include <functional>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vulkan/vulkan.h>

#include "common/command_recorder.h"
#include "common/graphics_capabilities.h"

namespace kpengine::graphics
{
    class MeshManager;
    class VulkanBufferManager;
    class VulkanDescriptorSetManager;
    class VulkanPipelineManager;
    class VulkanRenderTargetManager;
    class VulkanBindlessTextureTable;
    class VulkanEditorBridge;
    class VulkanAccelerationStructureOwner;

    // Valid only between VulkanBackend::BeginFrame and EndFrame. It borrows all
    // services; VulkanBackend remains their owner and controls submission.
    class VulkanCommandRecorder final : public CommandRecorder
    {
    public:
        void Begin(VkCommandBuffer command_buffer, VulkanPipelineManager &pipeline_manager,
                   VulkanDescriptorSetManager &descriptor_set_manager,
                   VulkanBufferManager &buffer_manager, MeshManager &mesh_manager,
                   VulkanRenderTargetManager &render_target_manager,
                   VulkanBindlessTextureTable *bindless_table, uint32_t frame_index,
                   VulkanEditorBridge *presentation_bridge,
                   VulkanAccelerationStructureOwner *acceleration_structure_owner);

        bool BeginRenderTarget(RenderTargetHandle target) override;
        bool BeginRenderTargetWithColorLoad(RenderTargetHandle target, RenderTargetLoadOp load) override;
        bool BeginPresentation(const std::array<float, 4> *clear_color = nullptr) override;
        void EndRenderTarget() override;
        bool RequireRenderTargetUsage(RenderTargetHandle target, ResourceUsage usage,
                                      RenderTargetAttachmentScope scope) override;
        bool RequireBufferUsage(BufferHandle buffer, ResourceUsage usage) override;
        bool RequireAccelerationStructureUsage(AccelerationStructureHandle handle,
                                               ResourceUsage usage) override;
        bool RequireRenderTargetUsage(RenderTargetHandle target, ResourceUsage usage,
                                      RenderTargetAttachmentScope scope, ResourcePipelineStage stage) override;
        bool RequireBufferUsage(BufferHandle buffer, ResourceUsage usage, ResourcePipelineStage stage) override;
        bool RequireAccelerationStructureUsage(AccelerationStructureHandle handle,
                                               ResourceUsage usage, ResourcePipelineStage stage) override;
        bool BindPipeline(PipelineHandle pipeline) override;
        bool BindComputePipeline(PipelineHandle pipeline) override;
        bool DispatchCompute(const DispatchArguments &groups) override;
        bool DispatchComputeIndirect(BufferHandle buffer, size_t offset) override;
        bool DrawIndexedIndirect(BufferHandle buffer, size_t offset, uint32_t count, uint32_t stride) override;
        void SetCapabilities(const GraphicsCapabilities &caps) { capabilities_ = caps; }
        void BindMesh(MeshHandle mesh) override;
        bool BindGeometry(const GeometryView &geometry) override;
        bool BindResourceBindings(PipelineHandle pipeline,
                                  DescriptorSetHandle bindings,
                                  const DynamicUniformOffsets &dynamic_offsets = {}) override;
        bool BuildAccelerationStructures(
            std::span<const RayTracingBuildDesc> builds) override;
        bool BuildAccelerationStructures(
            std::span<const RayTracingBuildDesc> builds,
            const RayTracingBuildResources &resources) override;
        bool BindRayTracingPipeline(RayTracingPipelineHandle pipeline) override;
        bool BindRayTracingResourceBindings(DescriptorSetHandle bindings) override;
        bool DispatchRays(const RayTracingDispatchDesc &dispatch) override;

        void SetGeometryBufferResolvers(
            std::function<std::optional<BufferDesc>(BufferHandle)> desc_lookup,
            std::function<BufferHandle(BufferHandle)> handle_lookup)
        {
            get_geometry_buffer_desc_ = std::move(desc_lookup);
            get_geometry_buffer_handle_ = std::move(handle_lookup);
        }
        void SetViewport(const Viewport &viewport) override;
        void SetScissor(const Scissor &scissor) override;
        void DrawIndexed(uint32_t index_count, uint32_t instance_count,
                         uint32_t first_index, int32_t vertex_offset,
                         uint32_t first_instance) override;
        const ResourceBindingSetDesc *GetResourceBindings(DescriptorSetHandle handle) const override;
        const std::vector<std::vector<DescriptorBindingDesc>> *GetPipelineBindings(PipelineHandle handle) const override;
        const RayTracingResourceBindingSetDesc *GetRayTracingBindings(DescriptorSetHandle handle) const override;
        bool HasRecordingFailure() const noexcept override { return draws_suppressed_; }
        bool HasProfileCounters() const noexcept override { return true; }
        CommandRecorderProfileCounters GetProfileCounters() const override
        {
            return profile_counters_;
        }

    private:
        bool BeginRenderTarget(RenderTargetHandle target, std::optional<RenderTargetLoadOp> color_load);
        void ResetStateCache() noexcept;

        VkCommandBuffer command_buffer_ = VK_NULL_HANDLE;
        VulkanPipelineManager *pipeline_manager_ = nullptr;
        VulkanDescriptorSetManager *descriptor_set_manager_ = nullptr;
        VulkanBufferManager *buffer_manager_ = nullptr;
        MeshManager *mesh_manager_ = nullptr;
        VulkanRenderTargetManager *render_target_manager_ = nullptr;
        VulkanBindlessTextureTable *bindless_table_ = nullptr;
        VulkanEditorBridge *presentation_bridge_ = nullptr;
        VulkanAccelerationStructureOwner *acceleration_structure_owner_ = nullptr;
        uint32_t frame_index_ = 0;
        uint32_t recorded_index_count_ = 0;
        uint32_t recorded_first_index_ = 0;
        size_t recorded_index_offset_ = 0;
        IndexElementType recorded_index_type_ = IndexElementType::UInt32;
        PipelineHandle recorded_pipeline_;
        PipelineHandle recorded_compute_pipeline_;
        GraphicsCapabilities capabilities_;
        bool ComputeReady() const;
        bool RejectCommand() { draws_suppressed_ = true; return false; }
        MeshHandle recorded_mesh_;
        bool recorded_geometry_ = false;
        PipelineHandle validated_pipeline_;
        RenderTargetHandle validated_target_;
        bool cached_pipeline_compatibility_ = false;
        DescriptorSetHandle recorded_bindings_;
        PipelineHandle recorded_bindings_pipeline_;
        DynamicUniformOffsets recorded_dynamic_offsets_;
        RayTracingPipelineHandle recorded_ray_tracing_pipeline_;
        DescriptorSetHandle recorded_ray_tracing_bindings_;
        RenderTargetHandle active_target_;
        // Suppresses draws when the bound pipeline's attachment formats do not
        // match the active render target; recording stays pass-scoped instead of
        // submitting a pipeline-state mismatch to the driver.
        bool draws_suppressed_ = false;
        bool presentation_active_ = false;
        std::unordered_map<BufferHandle, std::pair<ResourceUsage, ResourcePipelineStage>> buffer_usage_cache_;
        std::function<std::optional<BufferDesc>(BufferHandle)> get_geometry_buffer_desc_;
        std::function<BufferHandle(BufferHandle)> get_geometry_buffer_handle_;
        CommandRecorderProfileCounters profile_counters_{};
    };
}

#endif
