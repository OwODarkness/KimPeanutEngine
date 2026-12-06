#ifndef KPENGINE_RUNTIME_RENDER_FRAME_CONTEXT_H
#define KPENGINE_RUNTIME_RENDER_FRAME_CONTEXT_H

#include <cstddef>
#include <cstdint>
#include <chrono>
#include <cstring>
#include <span>
#include <unordered_map>
#include <vector>

#include "graphics/backend/common/render_backend.h"
#include "render/light/light_gpu_data.h"
#include "render/material/material_system.h"
#include "render/render_submission_frame.h"

namespace kpengine::render
{
    class MaterialSystem;
    class RenderResourceResolver;

    // Data shared by all scene work submitted for one render frame.
    struct FrameGlobals
    {
        uint64_t frame_number = 0;
        float elapsed_seconds = 0.0f;
        float delta_seconds = 0.0f;
    };

    struct FrameContextProfileCounters
    {
        double uniform_write_cpu_ms = 0.0;
        uint64_t uniform_writes = 0;
        uint64_t uniform_write_bytes = 0;
        double material_resolution_cpu_ms = 0.0;
    };

    // A transient, frame-slot-owned material binding. The contained descriptor
    // set is released when its FrameContext is recycled.
    struct FrameMaterialBinding
    {
        graphics::PipelineHandle pipeline;
        graphics::DescriptorSetHandle descriptor_set;
        UniformAllocation constants;
        graphics::DynamicUniformOffsets dynamic_offsets;
        bool uses_bindless_textures = false;
        uint32_t frame_index = 0;
        uint64_t frame_number = 0;

        bool IsValid() const
        {
            return pipeline.IsValid() && descriptor_set.IsValid();
        }
    };

    struct FrameResourceBinding
    {
        graphics::DescriptorSetHandle descriptor_set;
        graphics::DynamicUniformOffsets dynamic_offsets;

        bool IsValid() const { return descriptor_set.IsValid(); }
    };

    // A frame-slot-local lighting UBO. It stays valid only until this
    // FrameContext is recycled; D5 will append its ResourceBinding to the
    // deferred-lighting pipeline's descriptor set.
    struct FrameLightingBinding
    {
        UniformAllocation data;
        uint32_t frame_index = 0;
        uint64_t frame_number = 0;

        bool IsValid() const { return data.IsValid(); }
        graphics::UniformBufferBinding GetResourceBinding() const
        {
            return {kFrameLightingDescriptorSet, kFrameLightingDescriptorBinding,
                    data.buffer, data.offset, data.range};
        }
    };

    // RenderSystem owns one logical context per backend frame slot. The backend
    // remains responsible for fences and deciding when that slot is safe to
    // recycle; this type will own only the render-layer transient allocations.
    class FrameContext : public RenderSubmissionFrame
    {
    public:
        uint32_t GetFrameIndex() const { return frame_index_; }
        const FrameGlobals &GetGlobals() const { return globals_; }
        bool IsActive() const override { return active_; }
        size_t GetUniformCapacity() const { return uniform_capacity_; }
        size_t GetUniformUsed() const { return uniform_cursor_; }
        size_t GetUniformAlignment() const { return uniform_alignment_; }
        graphics::Extent2D GetRenderExtent() const { return render_extent_; }

        UniformAllocation AllocateUniform(size_t size) override;
        // Stable payload writes must use this method or WriteFrameBuffer.
        UniformAllocation UpdateStableUniform(uint64_t key, const void *data, size_t size,
                                              size_t reserved_bytes = 0);
        FrameResourceBinding CreateOrGetStableBindingSet(
            uint64_t key, graphics::PipelineHandle pipeline,
            const std::vector<graphics::ResourceBinding> &bindings);
        graphics::DescriptorSetHandle AllocateResourceBindingSet(
            graphics::PipelineHandle pipeline,
            const graphics::ResourceBindingSetDesc &desc) override;
        bool WriteFrameBuffer(graphics::BufferHandle buffer, std::size_t offset,
                              std::span<const std::byte> data) override;
        FrameLightingBinding CreateLightingBinding(const LightGpuFrameData &lighting_data);
        graphics::StorageBufferBinding UploadReadOnlyStorage(std::span<const std::byte> bytes,
                                                             uint32_t binding);
        FrameMaterialBinding CreateMaterialBinding(
            const MaterialSystem &materials, const RenderResourceResolver &resolver,
            MaterialInstanceHandle material_instance,
            const std::vector<graphics::ResourceBinding> &draw_bindings,
            MaterialPass pass,graphics::PipelineHandle pipeline_override={});
        bool IsMaterialBindingCurrent(const FrameMaterialBinding &binding) const;
        FrameContextProfileCounters GetProfileCounters() const
        {
            return profile_counters_;
        }

        template <typename T>
        UniformAllocation AllocateUniform(const T &value)
        {
            UniformAllocation allocation = AllocateUniform(sizeof(T));
            if (allocation.IsValid())
            {
                const auto started = std::chrono::steady_clock::now();
                std::memcpy(allocation.mapped, &value, sizeof(T));
                RecordUniformWrite(
                    sizeof(T),
                    std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - started)
                        .count());
            }
            return allocation;
        }

        template <typename T>
        UniformAllocation UpdateStableUniform(uint64_t key, const T &value)
        {
            return UpdateStableUniform(key, &value, sizeof(T));
        }

        // RenderSystem is the normal owner. The explicit lifecycle also keeps the
        // standalone RHI example able to exercise the same render-layer path.
        void Initialize(graphics::RenderBackend &backend, size_t uniform_capacity);
        // Asks this slot to drop the descriptor sets and material records that
        // captured texture views, once its own submission fence has been waited.
        // A Vulkan image view must not be destroyed while any set still
        // references it, so the caller marks first and lets each slot release at
        // its own safe point. Bindings are rebuilt on next use.
        void InvalidateTextureBindings();
        void Begin(uint32_t frame_index, const FrameGlobals &globals,                   graphics::Extent2D render_extent);
        void End();
        void Cleanup();

    private:
        static constexpr uint32_t kMaterialConstantsBinding = 3;
        void ReleaseTransientBindings();
        void ReleaseStableBindings();

        struct StableUniformRecord
        {
            UniformAllocation allocation;
            std::vector<std::byte> uploaded_bytes;
            bool initialized = false;
        };

        struct StableBindingRecord
        {
            graphics::DescriptorSetHandle descriptor_set;
            std::vector<uint32_t> dynamic_bindings;
        };

        struct CachedMaterialRecord
        {
            UniformAllocation constants;
            std::vector<graphics::ResourceBinding> bindings;
            bool uses_bindless_textures = false;
        };
        void RecordUniformWrite(size_t bytes, double milliseconds) noexcept
        {
            ++profile_counters_.uniform_writes;
            profile_counters_.uniform_write_bytes += bytes;
            profile_counters_.uniform_write_cpu_ms += milliseconds;
        }

        graphics::RenderBackend *backend_ = nullptr;
        graphics::BufferHandle uniform_buffer_;
        void *uniform_mapped_ = nullptr;
        size_t uniform_capacity_ = 0;
        size_t uniform_alignment_ = 1;
        size_t uniform_cursor_ = 0;
        size_t stable_uniform_cursor_ = 0;
        uint32_t frame_index_ = 0;
        FrameGlobals globals_;
        graphics::Extent2D render_extent_;
        std::vector<graphics::DescriptorSetHandle> transient_binding_sets_;
        struct StorageSlot { graphics::BufferHandle buffer; size_t capacity = 0; };
        std::vector<StorageSlot> storage_slots_;
        size_t storage_cursor_ = 0;
        std::unordered_map<uint64_t, StableUniformRecord> stable_uniforms_;
        std::unordered_map<uint64_t, StableBindingRecord> stable_binding_sets_;
        std::unordered_map<uint64_t, CachedMaterialRecord> cached_materials_;
        bool active_ = false;
        // Set when a texture died; the next Begin() releases the bindings that
        // captured its view, after this slot's fence has been waited.
        bool invalidate_texture_bindings_ = false;
        FrameContextProfileCounters profile_counters_{};
    };
}

#endif
