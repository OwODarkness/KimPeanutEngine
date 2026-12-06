#include "vulkan_resource_usage.h"
#include "vulkan_command_recorder.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <string>

#include "common/mesh.h"
#include "common/mesh_manager.h"
#include "common/render_target_validation.h"
#include "log/logger.h"

#define KP_VULKAN_COMMAND_RECORDER_LOG_NAME "VulkanCommandRecorderLog"
#include "vulkan_buffer_manager.h"
#include "vulkan_bindless_texture_table.h"
#include "vulkan_descriptor_set_manager.h"
#include "vulkan_mesh.h"
#include "vulkan_pipeline_manager.h"
#include "vulkan_render_target_manager.h"
#include "vulkan_editor_bridge.h"
#include "vulkan_acceleration_structure_owner.h"

namespace kpengine::graphics
{
    void VulkanCommandRecorder::ResetStateCache() noexcept
    {
        recorded_pipeline_ = {};
        recorded_compute_pipeline_ = {};
        recorded_mesh_ = {};
        validated_pipeline_ = {};
        validated_target_ = {};
        cached_pipeline_compatibility_ = false;
        recorded_bindings_ = {};
        recorded_bindings_pipeline_ = {};
        recorded_dynamic_offsets_.clear();
        recorded_ray_tracing_pipeline_ = {};
        recorded_ray_tracing_bindings_ = {};
        recorded_index_count_ = 0;
        recorded_first_index_ = 0;
        recorded_index_offset_ = 0;
        recorded_index_type_ = IndexElementType::UInt32;
        recorded_geometry_ = false;
    }

    void VulkanCommandRecorder::Begin(
        VkCommandBuffer command_buffer, VulkanPipelineManager &pipeline_manager,
        VulkanDescriptorSetManager &descriptor_set_manager,
        VulkanBufferManager &buffer_manager, MeshManager &mesh_manager,
        VulkanRenderTargetManager &render_target_manager,
        VulkanBindlessTextureTable *bindless_table, uint32_t frame_index,
        VulkanEditorBridge *presentation_bridge,
        VulkanAccelerationStructureOwner *acceleration_structure_owner)
    {
        command_buffer_ = command_buffer;
        pipeline_manager_ = &pipeline_manager;
        descriptor_set_manager_ = &descriptor_set_manager;
        buffer_manager_ = &buffer_manager;
        mesh_manager_ = &mesh_manager;
        render_target_manager_ = &render_target_manager;
        bindless_table_ = bindless_table;
        frame_index_ = frame_index;
        presentation_bridge_ = presentation_bridge;
        acceleration_structure_owner_ = acceleration_structure_owner;
        presentation_active_ = false;
        active_target_ = {};
        draws_suppressed_ = false;
        buffer_usage_cache_.clear();
        ResetStateCache();
        profile_counters_ = {};
    }

    bool VulkanCommandRecorder::BeginRenderTarget(RenderTargetHandle target)
    {
        return BeginRenderTarget(target, std::nullopt);
    }

    bool VulkanCommandRecorder::BeginRenderTargetWithColorLoad(RenderTargetHandle target,
                                                               RenderTargetLoadOp load)
    {
        return BeginRenderTarget(target, load);
    }

    bool VulkanCommandRecorder::BeginRenderTarget(
        RenderTargetHandle target, std::optional<RenderTargetLoadOp> color_load)
    {
        if (command_buffer_ == VK_NULL_HANDLE || !render_target_manager_ ||
            active_target_.IsValid() || presentation_active_)
        {
            draws_suppressed_ = true;
            return false;
        }

        draws_suppressed_ = false;
        if (!render_target_manager_->BeginRendering(command_buffer_, target, color_load))
        {
            draws_suppressed_ = true;
            return false;
        }
        active_target_ = target;
        ResetStateCache();
        return true;
    }

    bool VulkanCommandRecorder::BeginPresentation(const std::array<float, 4> *clear_color)
    {
        if (command_buffer_ == VK_NULL_HANDLE || active_target_.IsValid() ||
            presentation_active_ || presentation_bridge_ == nullptr ||
            !presentation_bridge_->BeginPresentation(clear_color))
        {
            draws_suppressed_ = true;
            return false;
        }
        presentation_active_ = true;
        draws_suppressed_ = false;
        ResetStateCache();
        return true;
    }

    void VulkanCommandRecorder::EndRenderTarget()
    {
        if (presentation_active_)
        {
            if (presentation_bridge_ != nullptr)
            {
                presentation_bridge_->EndPresentation();
            }
            presentation_active_ = false;
            draws_suppressed_ = false;
            ResetStateCache();
            return;
        }
        if (command_buffer_ != VK_NULL_HANDLE)
        {
            render_target_manager_->EndRendering(command_buffer_);
        }
        active_target_ = {};
        ResetStateCache();
    }

    bool VulkanCommandRecorder::RequireRenderTargetUsage(RenderTargetHandle target,
                                                         ResourceUsage usage,
                                                         RenderTargetAttachmentScope scope)
    {
        if (command_buffer_ == VK_NULL_HANDLE || !render_target_manager_)
        {
            return false;
        }
        return render_target_manager_->RequireUsage(command_buffer_, target, usage, scope);
    }

    bool VulkanCommandRecorder::RequireRenderTargetUsage(
        RenderTargetHandle target, ResourceUsage usage, RenderTargetAttachmentScope scope,
        ResourcePipelineStage stage)
    {
        return command_buffer_ != VK_NULL_HANDLE && render_target_manager_ &&
               render_target_manager_->RequireUsage(command_buffer_, target, usage, scope, stage);
    }

    bool VulkanCommandRecorder::RequireBufferUsage(BufferHandle buffer, ResourceUsage usage)
    {
        return RequireBufferUsage(buffer, usage, ResourcePipelineStage::Automatic);
    }

    bool VulkanCommandRecorder::RequireBufferUsage(
        BufferHandle buffer, ResourceUsage usage, ResourcePipelineStage stage)
    {
        if (command_buffer_ == VK_NULL_HANDLE || !buffer_manager_ || !buffer.IsValid() ||
            active_target_.IsValid() || presentation_active_)
        {
            return false;
        }
        BufferHandle native = buffer;
        if (get_geometry_buffer_handle_)
        {
            const auto resolved = get_geometry_buffer_handle_(buffer);
            if (resolved.IsValid()) native = resolved;
            else if ((buffer.id & 0x80000000u) != 0) return false;
        }
        VulkanBufferResource *const resource = buffer_manager_->GetBufferResource(native);
        if (resource == nullptr)
        {
            return false;
        }
        if (usage == ResourceUsage::Undefined)
        {
            return true;
        }
        if (usage == ResourceUsage::ColorAttachment || usage == ResourceUsage::DepthAttachment ||
            usage == ResourceUsage::Present)
        {
            return false;
        }
        const auto previous = buffer_usage_cache_.find(buffer);
        if (get_geometry_buffer_desc_)
        {
            const auto desc = get_geometry_buffer_desc_(buffer);
            if (desc)
            {
                const auto required = usage == ResourceUsage::StorageWrite ? BufferUsage::StorageWrite
                    : usage == ResourceUsage::StorageRead ? BufferUsage::StorageRead
                    : usage == ResourceUsage::IndirectArguments ? BufferUsage::Indirect
                    : usage == ResourceUsage::VertexInput ? BufferUsage::Vertex
                    : usage == ResourceUsage::IndexInput ? BufferUsage::Index : BufferUsage::None;
                if (!SupportsBufferUsage(*desc, required)) return false;
            }
        }
        const bool writes = usage == ResourceUsage::StorageWrite ||
                            usage == ResourceUsage::TransferDestination ||
                            usage == ResourceUsage::AccelerationStructureBuildOutput;
        if (!writes && previous != buffer_usage_cache_.end() &&
            previous->second == std::pair{usage, stage})
        {
            return true;
        }

        VkPipelineStageFlags2 destination_stage = VulkanResourceStage(stage);
        VkAccessFlags2 destination_access = writes
            ? VK_ACCESS_2_MEMORY_WRITE_BIT : VK_ACCESS_2_MEMORY_READ_BIT;
        switch (usage)
        {
        case ResourceUsage::IndirectArguments:
            destination_stage = VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT;
            destination_access = VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT;
            break;
        case ResourceUsage::VertexInput:
            destination_stage = VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT;
            destination_access = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT;
            break;
        case ResourceUsage::IndexInput:
            destination_stage = VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT;
            destination_access = VK_ACCESS_2_INDEX_READ_BIT;
            break;
        case ResourceUsage::Sampled:
            destination_stage = VulkanResourceStage(stage);
            destination_access = VK_ACCESS_2_SHADER_READ_BIT;
            break;
        case ResourceUsage::TransferSource:
            destination_stage = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            destination_access = VK_ACCESS_2_TRANSFER_READ_BIT;
            break;
        case ResourceUsage::TransferDestination:
            destination_stage = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            destination_access = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            break;
        case ResourceUsage::StorageRead:
            destination_access = stage == ResourcePipelineStage::Automatic
                ? VK_ACCESS_2_MEMORY_READ_BIT : VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
            break;
        case ResourceUsage::StorageWrite:
            destination_access = stage == ResourcePipelineStage::Automatic
                ? VK_ACCESS_2_MEMORY_WRITE_BIT : VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
            break;
        case ResourceUsage::AccelerationStructureBuildInput:
        case ResourceUsage::AccelerationStructureBuildOutput:
            destination_stage = VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
            destination_access = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
            break;
        case ResourceUsage::AccelerationStructureRead:
            destination_access = VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR;
            break;
        case ResourceUsage::Undefined:
        case ResourceUsage::ColorAttachment:
        case ResourceUsage::DepthAttachment:
        case ResourceUsage::Present:
            break;
        }

        VkBufferMemoryBarrier2 barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2;
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        barrier.dstStageMask = destination_stage;
        barrier.dstAccessMask = destination_access;
        barrier.buffer = resource->buffer;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.offset = 0;
        barrier.size = VK_WHOLE_SIZE;

        VkDependencyInfo dependency{};
        dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dependency.bufferMemoryBarrierCount = 1;
        dependency.pBufferMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(command_buffer_, &dependency);
        buffer_usage_cache_[buffer] = {usage, stage};
        return true;
    }

    bool VulkanCommandRecorder::RequireAccelerationStructureUsage(
        AccelerationStructureHandle handle, ResourceUsage usage)
    {
        return acceleration_structure_owner_ &&
               acceleration_structure_owner_->RequireUsage(command_buffer_, handle, usage);
    }

    bool VulkanCommandRecorder::RequireAccelerationStructureUsage(
        AccelerationStructureHandle handle, ResourceUsage usage, ResourcePipelineStage stage)
    {
        return acceleration_structure_owner_ &&
               acceleration_structure_owner_->RequireUsage(command_buffer_, handle, usage, stage);
    }

    bool VulkanCommandRecorder::BuildAccelerationStructures(
        std::span<const RayTracingBuildDesc> builds)
    {
        const bool emitted = acceleration_structure_owner_ &&
               acceleration_structure_owner_->Build(command_buffer_, builds);
        if (emitted) profile_counters_.acceleration_structure_builds_emitted += builds.size();
        return emitted;
    }

    bool VulkanCommandRecorder::BuildAccelerationStructures(
        std::span<const RayTracingBuildDesc> builds,
        const RayTracingBuildResources &resources)
    {
        const bool emitted = acceleration_structure_owner_ &&
               acceleration_structure_owner_->Build(command_buffer_, builds, resources);
        if (emitted) profile_counters_.acceleration_structure_builds_emitted += builds.size();
        return emitted;
    }

    bool VulkanCommandRecorder::BindRayTracingPipeline(RayTracingPipelineHandle pipeline)
    {
        if (command_buffer_ == VK_NULL_HANDLE || !acceleration_structure_owner_ ||
            acceleration_structure_owner_->GetNativeRayTracingPipeline(pipeline) == VK_NULL_HANDLE)
            return false;
        if (recorded_ray_tracing_pipeline_ != pipeline)
        {
            vkCmdBindPipeline(command_buffer_, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR,
                              acceleration_structure_owner_->GetNativeRayTracingPipeline(pipeline));
            recorded_ray_tracing_pipeline_ = pipeline;
            recorded_ray_tracing_bindings_ = {};
        }
        return true;
    }

    bool VulkanCommandRecorder::BindRayTracingResourceBindings(DescriptorSetHandle bindings)
    {
        if (command_buffer_ == VK_NULL_HANDLE || !acceleration_structure_owner_ ||
            !recorded_ray_tracing_pipeline_.IsValid() ||
            acceleration_structure_owner_->GetRayTracingDescriptorSet(bindings) == VK_NULL_HANDLE)
            return false;
        recorded_ray_tracing_bindings_ = bindings;
        return true;
    }

    bool VulkanCommandRecorder::DispatchRays(const RayTracingDispatchDesc &dispatch)
    {
        if (!acceleration_structure_owner_ ||
            recorded_ray_tracing_pipeline_ != dispatch.pipeline ||
            recorded_ray_tracing_bindings_ != dispatch.bindings)
            return false;
        const VkDescriptorSet descriptor_set =
            acceleration_structure_owner_->GetRayTracingDescriptorSet(dispatch.bindings);
        const VkPipelineLayout layout =
            acceleration_structure_owner_->GetRayTracingPipelineLayout(dispatch.pipeline);
        const uint32_t set_index =
            acceleration_structure_owner_->GetRayTracingDescriptorSetIndex(dispatch.bindings);
        if (descriptor_set == VK_NULL_HANDLE || layout == VK_NULL_HANDLE || set_index == UINT32_MAX)
            return false;
        std::array<VkDescriptorSet, 2> descriptor_sets{descriptor_set, VK_NULL_HANDLE};
        uint32_t descriptor_set_count = 1;
        if (acceleration_structure_owner_->UsesBindlessTextureTable(dispatch.pipeline))
        {
            if (!bindless_table_)
                return false;
            descriptor_sets[1] = bindless_table_->GetDescriptorSet(frame_index_);
            if (descriptor_sets[1] == VK_NULL_HANDLE)
                return false;
            descriptor_set_count = 2;
        }
        vkCmdBindDescriptorSets(command_buffer_, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR,
                                layout, set_index, descriptor_set_count,
                                descriptor_sets.data(), 0, nullptr);
        const bool emitted = acceleration_structure_owner_->TraceRays(command_buffer_, dispatch);
        if (emitted) ++profile_counters_.ray_dispatches_emitted;
        return emitted;
    }

    bool VulkanCommandRecorder::BindPipeline(PipelineHandle pipeline)
    {
        ++profile_counters_.pipeline_bind_requests;
        if (command_buffer_ == VK_NULL_HANDLE)
        {
            draws_suppressed_ = true;
            return false;
        }
        const VulkanPipelineResource *resource = pipeline_manager_->GetPipelineResource(pipeline);
        if (!resource || resource->compute)
        {
            draws_suppressed_ = true;
            ResetStateCache();
            return false;
        }
        if (recorded_pipeline_ == pipeline && !draws_suppressed_)
        {
            return true;
        }

        const bool validation_cached = validated_pipeline_ == pipeline &&
                                       validated_target_ == active_target_;
        if (validation_cached && !cached_pipeline_compatibility_)
        {
            draws_suppressed_ = true;
            return false;
        }

        const RenderTargetDesc *target_desc =
            render_target_manager_ ? render_target_manager_->GetDesc(active_target_) : nullptr;
        bool compatible = true;
        if (!validation_cached && target_desc)
        {
            const auto validation_started = std::chrono::steady_clock::now();
            PipelineDesc pipeline_desc{};
            pipeline_desc.color_attachment_formats = resource->color_attachment_formats;
            pipeline_desc.depth_attachment_format = resource->depth_attachment_format;
            pipeline_desc.multisample_state.rasterization_samples =
                resource->rasterization_samples;
            std::string error;
            compatible =
                ValidateRenderTargetPipelineCompatibility(*target_desc, pipeline_desc, &error);
            if (compatible && target_desc->depth.has_value() &&
                resource->depth_attachment_format == TextureFormat::TEXTURE_FORMAT_UNKNOW)
            {
                // Vulkan dynamic rendering needs the depth format in the
                // pipeline even when the shader does not write depth. The
                // common contract permits this on APIs that bind an unused
                // depth attachment, so keep the stricter rule at translation.
                compatible = false;
                error = "Vulkan pipeline must declare the target depth format";
            }
            ++profile_counters_.pipeline_validation_calls;
            profile_counters_.pipeline_validation_cpu_ms +=
                std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - validation_started)
                    .count();
            if (!compatible)
            {
                KP_LOG(KP_VULKAN_COMMAND_RECORDER_LOG_NAME, LOG_LEVEL_ERROR,
                       "Rejected pipeline for incompatible render target: %s", error.c_str());
            }
        }
        validated_pipeline_ = pipeline;
        validated_target_ = active_target_;
        cached_pipeline_compatibility_ = compatible;
        if (!compatible)
        {
            draws_suppressed_ = true;
            ResetStateCache();
            return false;
        }
        draws_suppressed_ = false;
        {
            vkCmdBindPipeline(command_buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, resource->pipeline);
            if (bindless_table_ && bindless_table_->IsReady())
            {
                const VkDescriptorSet descriptor_set = bindless_table_->GetDescriptorSet(frame_index_);
                if (descriptor_set != VK_NULL_HANDLE)
                {
                    vkCmdBindDescriptorSets(command_buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                            resource->layout,
                                            BindlessTextureTableLayout::descriptor_set, 1,
                                            &descriptor_set, 0, nullptr);
                }
            }
            recorded_pipeline_ = pipeline;
            recorded_mesh_ = {};
            recorded_bindings_ = {};
            recorded_bindings_pipeline_ = {};
            recorded_dynamic_offsets_.clear();
            ++profile_counters_.pipeline_bind_emitted;
        }
        return true;
    }

    void VulkanCommandRecorder::BindMesh(MeshHandle mesh)
    {
        ++profile_counters_.mesh_bind_requests;
        const auto reject = [this]()
        {
            recorded_mesh_ = {};
            recorded_geometry_ = false;
            recorded_index_count_ = 0;
            recorded_first_index_ = 0;
            recorded_index_offset_ = 0;
            draws_suppressed_ = true;
        };
        if (command_buffer_ == VK_NULL_HANDLE)
        {
            reject();
            return;
        }
        if (recorded_mesh_ == mesh && recorded_pipeline_.IsValid() &&
            !recorded_geometry_ && !draws_suppressed_)
        {
            return;
        }
        Mesh *mesh_object = mesh_manager_->GetMesh(mesh);
        const auto *mesh_resource = mesh_object ? static_cast<const VulkanMeshResource *>(
            mesh_object->GetMeshHandle().native) : nullptr;
        if (!mesh_resource || mesh_resource->index_count == 0)
        {
            reject();
            return;
        }
        VulkanBufferResource *vertex = buffer_manager_->GetBufferResource(mesh_resource->vertex_handle);
        VulkanBufferResource *index = buffer_manager_->GetBufferResource(mesh_resource->index_handle);
        if (!vertex || !index)
        {
            reject();
            return;
        }
        const VkBuffer vertex_buffers[] = {vertex->buffer};
        const VkDeviceSize offsets[] = {0};
        vkCmdBindVertexBuffers(command_buffer_, 0, 1, vertex_buffers, offsets);
        vkCmdBindIndexBuffer(command_buffer_, index->buffer, 0, VK_INDEX_TYPE_UINT32);
        recorded_index_count_ = mesh_resource->sections.empty()
                                    ? mesh_resource->index_count
                                    : static_cast<uint32_t>(mesh_resource->sections[0].index_count);
        recorded_first_index_ = mesh_resource->sections.empty()
                                    ? 0u
                                    : static_cast<uint32_t>(mesh_resource->sections[0].index_start);
        recorded_index_offset_ = 0;
        recorded_index_type_ = IndexElementType::UInt32;
        recorded_geometry_ = false;
        recorded_mesh_ = mesh;
        draws_suppressed_ = false;
        ++profile_counters_.mesh_bind_emitted;
    }

    bool VulkanCommandRecorder::BindGeometry(const GeometryView &geometry)
    {
        ++profile_counters_.mesh_bind_requests;
        VulkanPipelineResource *const pipeline = pipeline_manager_
                                                     ? pipeline_manager_->GetPipelineResource(
                                                           recorded_pipeline_)
                                                     : nullptr;
        if (!pipeline || !buffer_manager_ || !get_geometry_buffer_desc_ ||
            !get_geometry_buffer_handle_)
        {
            recorded_mesh_ = {};
            recorded_geometry_ = false;
            draws_suppressed_ = true;
            return false;
        }

        std::string error;
        if (!ValidateGeometryView(geometry, pipeline->binding_descs,
                                  get_geometry_buffer_desc_, &error))
        {
            KP_LOG(KP_VULKAN_COMMAND_RECORDER_LOG_NAME, LOG_LEVEL_ERROR,
                   "Rejected geometry view: %s", error.c_str());
            recorded_mesh_ = {};
            recorded_geometry_ = false;
            recorded_index_count_ = 0;
            recorded_first_index_ = 0;
            draws_suppressed_ = true;
            return false;
        }

        for (const VertexBufferView &view : geometry.vertices)
        {
            const BufferHandle native_handle = get_geometry_buffer_handle_(view.buffer);
            VulkanBufferResource *const vertex =
                buffer_manager_->GetBufferResource(native_handle);
            const auto binding_it = std::find_if(
                pipeline->binding_descs.begin(), pipeline->binding_descs.end(),
                [&view](const VertexBindingDesc &binding) {
                    return binding.binding == view.binding;
                });
            if (!vertex || binding_it == pipeline->binding_descs.end())
            {
                recorded_mesh_ = {};
                recorded_geometry_ = false;
                draws_suppressed_ = true;
                return false;
            }
            const VkBuffer buffer = vertex->buffer;
            const VkDeviceSize offset = static_cast<VkDeviceSize>(view.offset);
            vkCmdBindVertexBuffers(command_buffer_, view.binding, 1, &buffer, &offset);
        }

        const BufferHandle native_index_handle = get_geometry_buffer_handle_(geometry.indices.buffer);
        VulkanBufferResource *const index = buffer_manager_->GetBufferResource(native_index_handle);
        if (!index)
        {
            recorded_mesh_ = {};
            recorded_geometry_ = false;
            draws_suppressed_ = true;
            return false;
        }
        const VkIndexType index_type = geometry.indices.type == IndexElementType::UInt16
                                           ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
        vkCmdBindIndexBuffer(command_buffer_, index->buffer,
                             static_cast<VkDeviceSize>(geometry.indices.offset), index_type);
        recorded_mesh_ = {};
        recorded_geometry_ = true;
        recorded_index_type_ = geometry.indices.type;
        recorded_index_count_ = 0;
        recorded_first_index_ = 0;
        recorded_index_offset_ = geometry.indices.offset;
        draws_suppressed_ = false;
        return true;
    }

    const ResourceBindingSetDesc *VulkanCommandRecorder::GetResourceBindings(DescriptorSetHandle handle) const
    {
        return descriptor_set_manager_ ? descriptor_set_manager_->GetDescription(handle) : nullptr;
    }

    const RayTracingResourceBindingSetDesc *VulkanCommandRecorder::GetRayTracingBindings(DescriptorSetHandle handle) const
    {
        return acceleration_structure_owner_ ? acceleration_structure_owner_->GetBindingDescription(handle) : nullptr;
    }

    bool VulkanCommandRecorder::BindResourceBindings(PipelineHandle pipeline,
                                                      DescriptorSetHandle bindings,
                                                      const DynamicUniformOffsets &dynamic_offsets)
    {
        ++profile_counters_.resource_binding_bind_requests;
        if (command_buffer_ == VK_NULL_HANDLE)
        {
            draws_suppressed_ = true;
            return false;
        }
        if (!pipeline_manager_ || !descriptor_set_manager_)
        {
            draws_suppressed_ = true;
            return false;
        }
        VulkanPipelineResource *pipeline_resource = pipeline_manager_->GetPipelineResource(pipeline);
        if (pipeline_resource && pipeline_resource->compute && !dynamic_offsets.empty()) return RejectCommand();
        const VkDescriptorSet descriptor_set = descriptor_set_manager_->GetDescriptorSet(bindings);
        if (pipeline_resource && descriptor_set != VK_NULL_HANDLE &&
            descriptor_set_manager_->MatchesPipeline(bindings, pipeline) &&
            (pipeline_resource->compute ? recorded_compute_pipeline_ == pipeline : recorded_pipeline_ == pipeline))
        {
            if (recorded_bindings_pipeline_ == pipeline && recorded_bindings_ == bindings &&
                recorded_dynamic_offsets_ == dynamic_offsets)
            {
                return true;
            }
            vkCmdBindDescriptorSets(command_buffer_, pipeline_resource->compute ? VK_PIPELINE_BIND_POINT_COMPUTE : VK_PIPELINE_BIND_POINT_GRAPHICS,
                                    pipeline_resource->layout, descriptor_set_manager_->GetDescription(bindings)->set, 1, &descriptor_set,
                                    static_cast<uint32_t>(dynamic_offsets.size()),
                                    dynamic_offsets.empty() ? nullptr : dynamic_offsets.data());
            recorded_bindings_pipeline_ = pipeline;
            recorded_bindings_ = bindings;
            recorded_dynamic_offsets_ = dynamic_offsets;
            ++profile_counters_.resource_binding_bind_emitted;
            return true;
        }
        draws_suppressed_ = true;
        return false;
    }

    const std::vector<std::vector<DescriptorBindingDesc>> *VulkanCommandRecorder::GetPipelineBindings(PipelineHandle handle) const
    {
        const auto *pipeline = pipeline_manager_ ? pipeline_manager_->GetPipelineResource(handle) : nullptr;
        return pipeline ? &pipeline->binding_descriptions : nullptr;
    }

    void VulkanCommandRecorder::SetViewport(const Viewport &viewport)
    {
        if (command_buffer_ == VK_NULL_HANDLE) return;
        const VkViewport native{viewport.x, viewport.y + viewport.height,
                                viewport.width, -viewport.height,
                                viewport.min_depth, viewport.max_depth};
        vkCmdSetViewport(command_buffer_, 0, 1, &native);
    }

    bool VulkanCommandRecorder::BindComputePipeline(PipelineHandle pipeline)
    {
        if (!command_buffer_ || active_target_.IsValid() || presentation_active_ || !capabilities_.compute)
            return RejectCommand();
        const auto *resource = pipeline_manager_->GetPipelineResource(pipeline);
        if (!resource || !resource->compute) return RejectCommand();
        ++profile_counters_.pipeline_bind_requests;
        if (recorded_compute_pipeline_ != pipeline)
        {
            vkCmdBindPipeline(command_buffer_, VK_PIPELINE_BIND_POINT_COMPUTE, resource->pipeline);
            recorded_compute_pipeline_ = pipeline;
            recorded_bindings_pipeline_ = {};
            ++profile_counters_.pipeline_bind_emitted;
        }
        draws_suppressed_ = false;
        return true;
    }

    bool VulkanCommandRecorder::ComputeReady() const
    {
        if (!command_buffer_ || active_target_.IsValid() || presentation_active_ || draws_suppressed_ ||
            !recorded_compute_pipeline_.IsValid()) return false;
        const auto *pipeline = pipeline_manager_->GetPipelineResource(recorded_compute_pipeline_);
        return pipeline && pipeline->compute && (pipeline->binding_descriptions.empty() ||
            pipeline->binding_descriptions[0].empty() ||
            (recorded_bindings_pipeline_ == recorded_compute_pipeline_ &&
             descriptor_set_manager_->MatchesPipeline(recorded_bindings_, recorded_compute_pipeline_)));
    }

    bool VulkanCommandRecorder::DispatchCompute(const DispatchArguments &groups)
    {
        if (!ComputeReady() || !capabilities_.ValidDispatch(groups)) return RejectCommand();
        if (groups.x && groups.y && groups.z) vkCmdDispatch(command_buffer_, groups.x, groups.y, groups.z);
        return true;
    }

    bool VulkanCommandRecorder::DispatchComputeIndirect(BufferHandle buffer, size_t offset)
    {
        if (!ComputeReady() || !capabilities_.SupportsComputeIndirect() || !get_geometry_buffer_desc_)
            return RejectCommand();
        const auto desc = get_geometry_buffer_desc_(buffer);
        if (!desc || !ValidateIndirectRange(*desc, offset, 1, sizeof(DispatchArguments), sizeof(DispatchArguments)))
            return RejectCommand();
        const auto native = get_geometry_buffer_handle_(buffer);
        const auto *resource = buffer_manager_->GetBufferResource(native);
        if (!resource) return RejectCommand();
        vkCmdDispatchIndirect(command_buffer_, resource->buffer, offset);
        return true;
    }

    bool VulkanCommandRecorder::DrawIndexedIndirect(BufferHandle buffer, size_t offset, uint32_t count, uint32_t stride)
    {
        if (!command_buffer_ || draws_suppressed_ || !recorded_pipeline_.IsValid() ||
            (!active_target_.IsValid() && !presentation_active_) ||
            (!recorded_geometry_ && !recorded_mesh_.IsValid()) ||
            !capabilities_.SupportsComputeIndirect() || !get_geometry_buffer_desc_) return RejectCommand();
        const auto *pipeline = pipeline_manager_->GetPipelineResource(recorded_pipeline_);
        if (!pipeline || pipeline->compute || (!pipeline->binding_descriptions.empty() &&
            !pipeline->binding_descriptions[0].empty() && (recorded_bindings_pipeline_ != recorded_pipeline_ ||
                !descriptor_set_manager_->MatchesPipeline(recorded_bindings_, recorded_pipeline_)))) return RejectCommand();
        const auto desc = get_geometry_buffer_desc_(buffer);
        if (!desc || !ValidateIndirectRange(*desc, offset, count, stride, sizeof(IndexedIndirectArguments)))
            return RejectCommand();
        if (!count) return true;
        const auto native = get_geometry_buffer_handle_(buffer);
        const auto *resource = buffer_manager_->GetBufferResource(native);
        if (!resource) return RejectCommand();
        while (count)
        {
            const uint32_t batch = std::min(count, capabilities_.max_draw_indirect_count);
            vkCmdDrawIndexedIndirect(command_buffer_, resource->buffer, offset, batch, stride);
            ++profile_counters_.draw_calls_emitted;
            offset += uint64_t(batch) * stride;
            count -= batch;
        }
        return true;
    }

    void VulkanCommandRecorder::SetScissor(const Scissor &scissor)
    {
        if (command_buffer_ == VK_NULL_HANDLE) return;
        const VkRect2D native{{scissor.x, scissor.y}, {scissor.width, scissor.height}};
        vkCmdSetScissor(command_buffer_, 0, 1, &native);
    }

    void VulkanCommandRecorder::DrawIndexed(uint32_t index_count, uint32_t instance_count,
                                             uint32_t first_index, int32_t vertex_offset,
                                             uint32_t first_instance)
    {
        if (command_buffer_ == VK_NULL_HANDLE || draws_suppressed_) return;
        const uint32_t count = index_count == 0 ? recorded_index_count_ : index_count;
        const uint32_t first = index_count == 0 ? recorded_first_index_ : first_index;
        if (count != 0)
        {
            vkCmdDrawIndexed(command_buffer_, count, instance_count, first,
                             vertex_offset, first_instance);
            ++profile_counters_.draw_calls_emitted;
            profile_counters_.instances_emitted += instance_count;
            profile_counters_.indices_emitted += uint64_t(count) * instance_count;
        }
    }
}
