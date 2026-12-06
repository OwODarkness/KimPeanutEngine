#ifndef KPENGINE_RUNTIME_GRAPHICS_RESOURCE_BINDING_H
#define KPENGINE_RUNTIME_GRAPHICS_RESOURCE_BINDING_H

#include <cstddef>
#include <cstdint>
#include <variant>
#include <vector>

#include "api.h"
#include "buffer_types.h"

namespace kpengine::graphics
{
    using DynamicUniformOffsets = std::vector<uint32_t>;

    struct UniformBufferBinding
    {
        uint32_t set = 0;
        uint32_t binding = 0;
        BufferHandle buffer;
        size_t offset = 0;
        size_t range = 0;
    };

    struct SampledTextureBinding
    {
        uint32_t set = 0;
        uint32_t binding = 0;
        TextureHandle texture;
        SamplerHandle sampler;
    };

    enum class StorageBindingAccess : uint8_t { ReadOnly, WriteOnly, ReadWrite };

    struct StorageBufferBinding
    {
        uint32_t set = 0;
        uint32_t binding = 0;
        BufferHandle buffer;
        size_t offset = 0;
        size_t range = 0;
        StorageBindingAccess access = StorageBindingAccess::ReadOnly;
    };

    inline bool ValidateStorageBufferBinding(const StorageBufferBinding &binding,
                                            const BufferDesc &desc, size_t alignment,
                                            size_t max_range) noexcept
    {
        return binding.buffer.IsValid() &&
               (binding.access == StorageBindingAccess::ReadOnly ||
                binding.access == StorageBindingAccess::WriteOnly || binding.access == StorageBindingAccess::ReadWrite) &&
               (binding.access == StorageBindingAccess::WriteOnly || SupportsBufferUsage(desc, BufferUsage::StorageRead)) &&
               (binding.access == StorageBindingAccess::ReadOnly || SupportsBufferUsage(desc, BufferUsage::StorageWrite)) &&
               alignment != 0 && binding.offset % alignment == 0 &&
               binding.range != 0 && binding.range <= max_range &&
               binding.offset <= desc.capacity_bytes &&
               binding.range <= desc.capacity_bytes - binding.offset;
    }

    struct AccelerationStructureBinding
    {
        uint32_t set = 0;
        uint32_t binding = 0;
        AccelerationStructureHandle acceleration_structure;
    };

    using ResourceBinding = std::variant<UniformBufferBinding, SampledTextureBinding,
                                         AccelerationStructureBinding, StorageBufferBinding>;

    struct ResourceBindingSetDesc
    {
        uint32_t set = 0;
        std::vector<ResourceBinding> bindings;
        // Persistent sets are owned by the caller until explicitly destroyed.
        // Frame-local sets remain eligible for backend frame-slot recycling.
        bool persistent = false;
    };
}

#endif
