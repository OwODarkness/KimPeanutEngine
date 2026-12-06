#include "vulkan_descriptor_set_manager.h"

#include <algorithm>
#include <chrono>
#include <limits>
#include <stdexcept>
#include <type_traits>

#include "common/sampler_manager.h"
#include "common/texture_manager.h"
#include "log/logger.h"
#include "vulkan_acceleration_structure_owner.h"
#include "vulkan_buffer_manager.h"
#include "vulkan_pipeline_manager.h"
#include "vulkan_sampler.h"
#include "vulkan_texture.h"

namespace kpengine::graphics
{
    void VulkanDescriptorSetManager::SetPipeline(DescriptorSetHandle handle, PipelineHandle pipeline)
    {
        const auto index = handle_system_.Get(handle);
        if (index < resources_.size() && resources_[index].handle == handle) resources_[index].pipeline = pipeline;
    }
    bool VulkanDescriptorSetManager::MatchesPipeline(DescriptorSetHandle handle, PipelineHandle pipeline) const
    {
        const auto index = handle_system_.Get(handle);
        return index < resources_.size() && resources_[index].handle == handle && resources_[index].pipeline == pipeline;
    }
    namespace
    {
        constexpr uint32_t kInitialDescriptorSets = 1024;
        constexpr uint32_t kInitialUniformDescriptors = 4096;
        constexpr uint32_t kInitialDynamicUniformDescriptors = 4096;
        constexpr uint32_t kInitialSampledTextureDescriptors = 4096;
        constexpr uint32_t kInitialAccelerationStructureDescriptors = 1024;

        uint32_t GrowCapacity(uint32_t current, uint32_t required)
        {
            const uint64_t doubled = static_cast<uint64_t>(current) * 2;
            const uint64_t target = std::max<uint64_t>(doubled, required);
            if (target > std::numeric_limits<uint32_t>::max())
            {
                throw std::runtime_error("descriptor pool arena capacity overflow");
            }
            return static_cast<uint32_t>(target);
        }

        bool HasCapacity(const VulkanDescriptorPoolArena &arena, uint32_t uniform_count,
                         uint32_t dynamic_uniform_count, uint32_t sampled_texture_count,
                         uint32_t acceleration_structure_count, uint32_t storage_count)
        {
            return storage_count <= arena.storage_capacity - arena.used_storage_descriptors &&
                   arena.used_sets < arena.max_sets &&
                   uniform_count <= arena.uniform_capacity - arena.used_uniform_descriptors &&
                   dynamic_uniform_count <= arena.dynamic_uniform_capacity -
                                               arena.used_dynamic_uniform_descriptors &&
                   sampled_texture_count <=
                       arena.sampled_texture_capacity - arena.used_sampled_texture_descriptors &&
                   acceleration_structure_count <= arena.acceleration_structure_capacity -
                                                       arena.used_acceleration_structure_descriptors;
        }
    }

    void VulkanDescriptorSetManager::Initialize(uint32_t frame_slot_count)
    {
        if (frame_slot_count == 0)
        {
            throw std::runtime_error("descriptor set manager requires a frame slot");
        }
        frame_arenas_.clear();
        frame_arenas_.resize(frame_slot_count);
        persistent_arenas_.clear();
        current_frame_slot_ = 0;
        frame_active_ = false;
    }

    void VulkanDescriptorSetManager::BeginFrame(VkDevice logical_device, uint32_t frame_slot)
    {
        if (frame_slot >= frame_arenas_.size())
        {
            throw std::runtime_error("descriptor set manager received an invalid frame slot");
        }

        // VulkanBackend calls this immediately after waiting for the slot's
        // fence. No command buffer can still reference descriptors from these
        // pools at this point.
        for (VulkanDescriptorPoolArena &arena : frame_arenas_[frame_slot])
        {
            if (vkResetDescriptorPool(logical_device, arena.pool, 0) != VK_SUCCESS)
            {
                throw std::runtime_error("failed to reset descriptor pool arena");
            }
            arena.used_sets = 0;
            arena.used_storage_descriptors = 0;
            arena.used_uniform_descriptors = 0;
            arena.used_dynamic_uniform_descriptors = 0;
            arena.used_sampled_texture_descriptors = 0;
            arena.used_acceleration_structure_descriptors = 0;
        }

        // FrameContext releases its old transient handles after Backend's
        // BeginFrame. Invalidate them here first, so a recycled handle id can
        // never resolve to a descriptor set from the new frame.
        for (VulkanDescriptorSetResource &resource : resources_)
        {
            if (resource.descriptor_set != VK_NULL_HANDLE && resource.frame_slot == frame_slot)
            {
                handle_system_.Destroy(resource.handle);
                resource = {};
            }
        }
        current_frame_slot_ = frame_slot;
        frame_active_ = true;
        profile_counters_ = {};
    }

    VulkanDescriptorPoolArena &VulkanDescriptorSetManager::CreateArena(
        VkDevice logical_device, std::vector<VulkanDescriptorPoolArena> &arenas,
        uint32_t required_sets,
        uint32_t required_uniform_descriptors, uint32_t required_dynamic_uniform_descriptors,
        uint32_t required_sampled_texture_descriptors,
        uint32_t required_acceleration_structure_descriptors,
        uint32_t required_storage_descriptors)
    {
        uint32_t max_sets = std::max(kInitialDescriptorSets, required_sets);
        uint32_t uniform_capacity =
            std::max(kInitialUniformDescriptors, required_uniform_descriptors);
        uint32_t dynamic_uniform_capacity =
            std::max(kInitialDynamicUniformDescriptors, required_dynamic_uniform_descriptors);
        uint32_t sampled_texture_capacity =
            std::max(kInitialSampledTextureDescriptors, required_sampled_texture_descriptors);
        uint32_t acceleration_structure_capacity =
            std::max(kInitialAccelerationStructureDescriptors,
                     required_acceleration_structure_descriptors);
        if (!arenas.empty())
        {
            const VulkanDescriptorPoolArena &previous = arenas.back();
            max_sets = GrowCapacity(previous.max_sets, required_sets);
            uniform_capacity = GrowCapacity(previous.uniform_capacity, required_uniform_descriptors);
            dynamic_uniform_capacity =
                GrowCapacity(previous.dynamic_uniform_capacity, required_dynamic_uniform_descriptors);
            sampled_texture_capacity =
                GrowCapacity(previous.sampled_texture_capacity, required_sampled_texture_descriptors);
            acceleration_structure_capacity = GrowCapacity(
                previous.acceleration_structure_capacity, required_acceleration_structure_descriptors);
        }

        const uint32_t storage_capacity = arenas.empty()
            ? std::max(1024u, required_storage_descriptors)
            : GrowCapacity(arenas.back().storage_capacity, required_storage_descriptors);
        const VkDescriptorPoolSize pool_sizes[] = {
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, storage_capacity},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, uniform_capacity},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, dynamic_uniform_capacity},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, sampled_texture_capacity},
            {VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, acceleration_structure_capacity}};
        VkDescriptorPoolCreateInfo pool_info{};
        pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pool_info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
        pool_info.maxSets = max_sets;
        pool_info.poolSizeCount = 5;
        pool_info.pPoolSizes = pool_sizes;

        VulkanDescriptorPoolArena arena{};
        arena.storage_capacity = storage_capacity;
        arena.max_sets = max_sets;
        arena.uniform_capacity = uniform_capacity;
        arena.dynamic_uniform_capacity = dynamic_uniform_capacity;
        arena.sampled_texture_capacity = sampled_texture_capacity;
        arena.acceleration_structure_capacity = acceleration_structure_capacity;
        if (vkCreateDescriptorPool(logical_device, &pool_info, nullptr, &arena.pool) != VK_SUCCESS)
        {
            throw std::runtime_error("failed to create descriptor pool arena");
        }
        arenas.push_back(arena);
        return arenas.back();
    }

    DescriptorSetHandle VulkanDescriptorSetManager::CreateResourceBindingSet(
        VkDevice logical_device, const VulkanPipelineResource &pipeline,
        const ResourceBindingSetDesc &desc, VulkanBufferManager &buffers,
        TextureManager &textures, SamplerManager &samplers,
        VulkanAccelerationStructureOwner *acceleration_structures, bool *pool_created,
        const std::function<BufferHandle(BufferHandle)> &resolve_storage)
    {
        if (pool_created)
        {
            *pool_created = false;
        }
        if (desc.set >= pipeline.descriptor_set_layouts.size())
        {
            throw std::runtime_error("descriptor set index is not declared by the pipeline");
        }
        if (frame_arenas_.empty())
        {
            throw std::runtime_error("descriptor set manager is not initialized");
        }

        const auto &layout_bindings = pipeline.descriptor_set_layouts[desc.set].bindings;
        const auto get_descriptor_type = [&layout_bindings](uint32_t binding)
        {
            const auto layout_binding = std::find_if(
                layout_bindings.begin(), layout_bindings.end(),
                [binding](const VkDescriptorSetLayoutBinding &candidate)
                {
                    return candidate.binding == binding;
                });
            if (layout_binding == layout_bindings.end())
            {
                throw std::runtime_error("resource binding " + std::to_string(binding) +
                                         " is not declared by the pipeline");
            }
            return layout_binding->descriptorType;
        };

        uint32_t storage_count = 0;
        uint32_t uniform_count = 0;
        uint32_t dynamic_uniform_count = 0;
        uint32_t sampled_texture_count = 0;
        uint32_t acceleration_structure_count = 0;
        for (const ResourceBinding &binding : desc.bindings)
        {
            std::visit([&](const auto &value) {
                using Binding = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<Binding, UniformBufferBinding>)
                {
                    if (get_descriptor_type(value.binding) == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC)
                    {
                        ++dynamic_uniform_count;
                    }
                    else
                    {
                        ++uniform_count;
                    }
                }
                else if constexpr (std::is_same_v<Binding, StorageBufferBinding>)
                {
                    if (get_descriptor_type(value.binding) != VK_DESCRIPTOR_TYPE_STORAGE_BUFFER)
                        throw std::runtime_error("storage binding type does not match pipeline layout");
                    ++storage_count;
                }
                else if constexpr (std::is_same_v<Binding, SampledTextureBinding>)
                {
                    ++sampled_texture_count;
                }
                else
                {
                    ++acceleration_structure_count;
                }
            }, binding);
        }

        const uint32_t resource_frame_slot = desc.persistent || !frame_active_
                                                 ? UINT32_MAX
                                                 : current_frame_slot_;
        auto &arenas = desc.persistent || !frame_active_
                           ? persistent_arenas_
                           : frame_arenas_[current_frame_slot_];
        const auto search_started = std::chrono::steady_clock::now();
        std::size_t arena_index = std::numeric_limits<std::size_t>::max();
        for (std::size_t index = 0; index < arenas.size(); ++index)
        {
            if (HasCapacity(arenas[index], uniform_count, dynamic_uniform_count,
                            sampled_texture_count, acceleration_structure_count, storage_count))
            {
                arena_index = index;
                break;
            }
        }
        if (arena_index == std::numeric_limits<std::size_t>::max())
        {
            CreateArena(logical_device, arenas, 1, uniform_count, dynamic_uniform_count,
                        sampled_texture_count, acceleration_structure_count, storage_count);
            arena_index = arenas.size() - 1;
            if (pool_created)
            {
                *pool_created = true;
            }
        }
        ++profile_counters_.searches;
        profile_counters_.search_cpu_ms +=
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - search_started)
                .count();

        VkDescriptorSetLayout layout = pipeline.descriptor_set_layouts[desc.set].layout;
        VkDescriptorSetAllocateInfo allocate_info{};
        allocate_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        allocate_info.descriptorPool = arenas[arena_index].pool;
        allocate_info.descriptorSetCount = 1;
        allocate_info.pSetLayouts = &layout;

        VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
        const auto allocation_started = std::chrono::steady_clock::now();
        VkResult allocate_result = vkAllocateDescriptorSets(logical_device, &allocate_info, &descriptor_set);
        if (allocate_result == VK_ERROR_OUT_OF_POOL_MEMORY || allocate_result == VK_ERROR_FRAGMENTED_POOL)
        {
            CreateArena(logical_device, arenas, 1, uniform_count, dynamic_uniform_count,
                        sampled_texture_count, acceleration_structure_count, storage_count);
            arena_index = arenas.size() - 1;
            allocate_info.descriptorPool = arenas[arena_index].pool;
            allocate_result = vkAllocateDescriptorSets(logical_device, &allocate_info, &descriptor_set);
            if (pool_created)
            {
                *pool_created = true;
            }
        }
        if (allocate_result != VK_SUCCESS)
        {
            throw std::runtime_error("failed to allocate descriptor set");
        }
        ++profile_counters_.allocations;
        profile_counters_.allocation_cpu_ms +=
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - allocation_started)
                .count();

        std::vector<VkWriteDescriptorSet> writes;
        std::vector<VkDescriptorBufferInfo> buffer_infos;
        std::vector<VkDescriptorImageInfo> image_infos;
        std::vector<VkWriteDescriptorSetAccelerationStructureKHR> acceleration_structure_infos;
        std::vector<VkAccelerationStructureKHR> acceleration_structures_native;
        writes.reserve(desc.bindings.size());
        buffer_infos.reserve(uniform_count + dynamic_uniform_count + storage_count);
        image_infos.reserve(sampled_texture_count);
        acceleration_structure_infos.reserve(acceleration_structure_count);
        acceleration_structures_native.reserve(acceleration_structure_count);

        for (const ResourceBinding &binding : desc.bindings)
        {
            std::visit([&](const auto &value) {
                using Binding = std::decay_t<decltype(value)>;
                VkWriteDescriptorSet write{};
                write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                write.dstSet = descriptor_set;
                write.dstBinding = value.binding;
                write.dstArrayElement = 0;
                write.descriptorCount = 1;

                if constexpr (std::is_same_v<Binding, UniformBufferBinding>)
                {
                    VulkanBufferResource *buffer = buffers.GetBufferResource(value.buffer);
                    if (!buffer)
                    {
                        throw std::runtime_error("invalid uniform-buffer handle");
                    }
                    const VkDescriptorType descriptor_type = get_descriptor_type(value.binding);
                    if (descriptor_type != VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER &&
                        descriptor_type != VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC)
                    {
                        throw std::runtime_error("uniform binding type does not match pipeline layout");
                    }
                    buffer_infos.push_back({buffer->buffer,
                                            descriptor_type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC
                                                ? 0
                                                : value.offset,
                                            value.range});
                    write.descriptorType = descriptor_type;
                    write.pBufferInfo = &buffer_infos.back();
                }
                else if constexpr (std::is_same_v<Binding, StorageBufferBinding>)
                {
                    const auto *buffer = resolve_storage
                        ? buffers.GetBufferResource(resolve_storage(value.buffer)) : nullptr;
                    if (!buffer) throw std::runtime_error("invalid storage-buffer handle");
                    buffer_infos.push_back({buffer->buffer, value.offset, value.range});
                    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                    write.pBufferInfo = &buffer_infos.back();
                }
                else if constexpr (std::is_same_v<Binding, SampledTextureBinding>)
                {
                    Texture *texture = textures.GetTexture(value.texture);
                    Sampler *sampler = samplers.GetSampler(value.sampler);
                    const bool sampleable =
                        texture && (static_cast<uint32_t>(texture->settings_.usage) &
                                    static_cast<uint32_t>(TextureUsage::TEXTURE_USAGE_SAMPLE)) != 0;
                    if (!sampleable || !sampler)
                    {
                        throw std::runtime_error("invalid sampled-texture binding");
                    }
                    const VulkanTextureResource texture_resource =
                        ConvertToVulkanTextureResource(texture->GetTextueHandle());
                    const VulkanSamplerResource sampler_resource =
                        ConvertToVulkanSamplerResource(sampler->GetSampleHandle());
                    image_infos.push_back({sampler_resource.sampler, texture_resource.view,
                                           VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
                    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                    write.pImageInfo = &image_infos.back();
                }
                else
                {
                    if (acceleration_structures == nullptr)
                    {
                        throw std::runtime_error("acceleration-structure binding has no owner");
                    }
                    acceleration_structures_native.push_back(
                        acceleration_structures->GetNativeAccelerationStructure(
                            value.acceleration_structure));
                    if (acceleration_structures_native.back() == VK_NULL_HANDLE ||
                        get_descriptor_type(value.binding) != VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR)
                    {
                        throw std::runtime_error("invalid acceleration-structure binding");
                    }
                    acceleration_structure_infos.push_back({});
                    auto &info = acceleration_structure_infos.back();
                    info.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR;
                    info.accelerationStructureCount = 1;
                    info.pAccelerationStructures = &acceleration_structures_native.back();
                    write.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
                    write.pNext = &info;
                }
                writes.push_back(write);
            }, binding);
        }

        const auto update_started = std::chrono::steady_clock::now();
        vkUpdateDescriptorSets(logical_device, static_cast<uint32_t>(writes.size()), writes.data(), 0, nullptr);
        ++profile_counters_.updates;
        profile_counters_.update_cpu_ms +=
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - update_started)
                .count();

        const DescriptorSetHandle handle = handle_system_.Create();
        if (handle.id == resources_.size())
        {
            resources_.emplace_back();
        }
        resources_[handle.id] = {descriptor_set, arenas[arena_index].pool,
                                 resource_frame_slot, arena_index, handle, desc};
        arenas[arena_index].used_storage_descriptors += storage_count;
        ++arenas[arena_index].used_sets;
        arenas[arena_index].used_uniform_descriptors += uniform_count;
        arenas[arena_index].used_dynamic_uniform_descriptors += dynamic_uniform_count;
        arenas[arena_index].used_sampled_texture_descriptors += sampled_texture_count;
        arenas[arena_index].used_acceleration_structure_descriptors += acceleration_structure_count;
        return handle;
    }

    bool VulkanDescriptorSetManager::DestroyResourceBindingSet(VkDevice logical_device,
                                                                DescriptorSetHandle handle)
    {
        const uint32_t index = handle_system_.Get(handle);
        if (index >= resources_.size() || resources_[index].descriptor_set == VK_NULL_HANDLE ||
            (resources_[index].frame_slot != UINT32_MAX &&
                (!frame_active_ || resources_[index].frame_slot != current_frame_slot_)))
        {
            return false;
        }
        VulkanDescriptorSetResource &resource = resources_[index];
        if (resource.descriptor_pool != VK_NULL_HANDLE)
        {
            vkFreeDescriptorSets(logical_device, resource.descriptor_pool, 1,
                                  &resource.descriptor_set);
        }
        resources_[index] = {};
        return handle_system_.Destroy(handle);
    }

    void VulkanDescriptorSetManager::DestroyAll(VkDevice logical_device)
    {
        for (VulkanDescriptorSetResource &resource : resources_)
        {
            if (resource.descriptor_set != VK_NULL_HANDLE)
            {
                handle_system_.Destroy(resource.handle);
                resource = {};
            }
        }
        for (auto &arenas : frame_arenas_)
        {
            for (VulkanDescriptorPoolArena &arena : arenas)
            {
                if (arena.pool != VK_NULL_HANDLE)
                {
                    vkDestroyDescriptorPool(logical_device, arena.pool, nullptr);
                    arena = {};
                }
            }
        }
        for (VulkanDescriptorPoolArena &arena : persistent_arenas_)
        {
            if (arena.pool != VK_NULL_HANDLE)
            {
                vkDestroyDescriptorPool(logical_device, arena.pool, nullptr);
                arena = {};
            }
        }
        persistent_arenas_.clear();
        frame_arenas_.clear();
    }

    const ResourceBindingSetDesc *VulkanDescriptorSetManager::GetDescription(DescriptorSetHandle handle) const
    {
        const uint32_t index = handle_system_.Get(handle);
        return index < resources_.size() && resources_[index].descriptor_set != VK_NULL_HANDLE
            ? &resources_[index].description : nullptr;
    }

    VkDescriptorSet VulkanDescriptorSetManager::GetDescriptorSet(DescriptorSetHandle handle)
    {
        const uint32_t index = handle_system_.Get(handle);
        if (index >= resources_.size() || resources_[index].descriptor_set == VK_NULL_HANDLE)
        {
            KP_LOG("VulkanDescriptorSetManagerLog", LOG_LEVEL_ERROR,
                   "failed to find descriptor set resource");
            return VK_NULL_HANDLE;
        }
        return resources_[index].descriptor_set;
    }
}
