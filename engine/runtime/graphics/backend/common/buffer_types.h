#ifndef KPENGINE_RUNTIME_GRAPHICS_BUFFER_TYPES_H
#define KPENGINE_RUNTIME_GRAPHICS_BUFFER_TYPES_H

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "api.h"
#include "enum.h"

namespace kpengine::graphics{
    enum class BufferRole
    {
        Vertex,
        Index,
        Storage
    };

    enum class BufferUpdateMode
    {
        Immutable,
        PerFrame,
        GpuOnly
    };

    enum class BufferUsage : uint32_t
    {
        None = 0, Vertex = 1, Index = 2, StorageRead = 4,
        StorageWrite = 8, Indirect = 16
    };

    constexpr BufferUsage operator|(BufferUsage a, BufferUsage b) noexcept
    { return static_cast<BufferUsage>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b)); }

    enum class IndexElementType
    {
        UInt16,
        UInt32
    };

    struct BufferDesc
    {
        BufferRole role = BufferRole::Vertex;
        BufferUpdateMode update_mode = BufferUpdateMode::Immutable;
        std::size_t capacity_bytes = 0;
        BufferUsage usages = BufferUsage::None;
    };

    constexpr bool SupportsBufferUsage(const BufferDesc &desc, BufferUsage usage) noexcept
    {
        const auto effective = desc.usages == BufferUsage::None
            ? (desc.role == BufferRole::Vertex ? BufferUsage::Vertex
                : desc.role == BufferRole::Index ? BufferUsage::Index : BufferUsage::StorageRead)
            : desc.usages;
        return (static_cast<uint32_t>(effective) & static_cast<uint32_t>(usage)) == static_cast<uint32_t>(usage);
    }

    struct IndexedIndirectArguments
    {
        uint32_t index_count = 0, instance_count = 0, first_index = 0;
        int32_t vertex_offset = 0;
        uint32_t first_instance = 0;
    };
    static_assert(sizeof(IndexedIndirectArguments) == 20);
    static_assert(offsetof(IndexedIndirectArguments, vertex_offset) == 12);

    struct DispatchArguments { uint32_t x = 0, y = 0, z = 0; };
    static_assert(sizeof(DispatchArguments) == 12);

    bool ValidateIndirectRange(const BufferDesc &desc, size_t offset, uint32_t count,
                               uint32_t stride, uint32_t argument_bytes) noexcept;

    struct VertexBufferView
    {
        uint32_t binding = 0;
        BufferHandle buffer;
        std::size_t offset = 0;
    };

    struct IndexBufferView
    {
        BufferHandle buffer;
        std::size_t offset = 0;
        IndexElementType type = IndexElementType::UInt32;
    };

    struct GeometryView
    {
        std::vector<VertexBufferView> vertices;
        IndexBufferView indices;
    };

    struct VertexBindingDesc
    {
        uint32_t binding;
        uint32_t stride;
        bool per_instance;
    };

    struct VertexAttributionDesc
    {
        uint32_t location;
        uint32_t binding;
        VertexFormat format;
        uint32_t offset;
    };

    using BufferDescLookup = std::function<std::optional<BufferDesc>(BufferHandle)>;

    bool ValidateBufferDesc(const BufferDesc &desc,
                            std::span<const std::byte> initial_data,
                            std::string *error = nullptr);

    bool ValidateGeometryView(const GeometryView &geometry,
                              const std::vector<VertexBindingDesc> &pipeline_bindings,
                              const BufferDescLookup &lookup,
                              std::string *error = nullptr);

}

#endif
