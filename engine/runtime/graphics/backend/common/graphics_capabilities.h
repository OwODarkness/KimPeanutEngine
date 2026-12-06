#ifndef KPENGINE_RUNTIME_GRAPHICS_GRAPHICS_CAPABILITIES_H
#define KPENGINE_RUNTIME_GRAPHICS_GRAPHICS_CAPABILITIES_H

#include <cstdint>

#include "bindless_texture.h"
#include "base/graphics_type.h"

namespace kpengine::graphics
{
    // Effective capabilities of the initialized common RHI path. A feature is
    // true only when the backend enables it and the common contract exposes it.
    struct GraphicsCapabilities
    {
        uint32_t max_sampled_textures_per_shader_stage = 0;
        bool bindless_textures = false;
        // Zero when the common bindless path is unavailable. A supporting
        // backend reports the usable table capacity, clamped to the common
        // ABI maximum in BindlessTextureTableLayout.
        uint32_t bindless_texture_table_capacity = 0;
        bool bc4_unorm_textures = false;
        bool bc5_unorm_textures = false;
        bool bc3_unorm_textures = false;
        bool bc3_srgb_textures = false;
        // These are effective capabilities, not raw extension probes. The
        // backend may set them only after the common RT contract and its
        // native owner are both complete.
        bool ray_tracing_contract = false;
        bool acceleration_structures = false;
        bool ray_query = false;
        bool ray_tracing_pipeline = false;
        bool ray_tracing_storage_image = false;
        uint64_t max_readonly_storage_buffer_bytes = 0;
        uint64_t storage_buffer_offset_alignment = 1;
        uint32_t max_color_attachments = 0;
        bool rg32f_render_targets = false;
        bool fragment_primitive_id = false;

        constexpr bool SupportsBindlessTextures() const noexcept
        {
            return bindless_textures &&
                   IsBindlessTextureTableCapacityValid(bindless_texture_table_capacity);
        }

        constexpr bool SupportsTextureFormat(TextureFormat format) const noexcept
        {
            switch (format)
            {
            case TextureFormat::TEXTURE_FORMAT_RG32F:
                return rg32f_render_targets;
            case TextureFormat::TEXTURE_FORMAT_BC4_UNORM:
                return bc4_unorm_textures;
            case TextureFormat::TEXTURE_FORMAT_BC5_UNORM:
                return bc5_unorm_textures;
            case TextureFormat::TEXTURE_FORMAT_BC3_UNORM:
                return bc3_unorm_textures;
            case TextureFormat::TEXTURE_FORMAT_BC3_SRGB:
                return bc3_srgb_textures;
            default:
                return true;
            }
        }

        constexpr bool SupportsRayQueryShadows() const noexcept
        {
            return ray_tracing_contract && acceleration_structures && ray_query;
        }

        constexpr bool SupportsRayTracingPipeline() const noexcept
        {
            return ray_tracing_contract && acceleration_structures &&
                   ray_tracing_pipeline && ray_tracing_storage_image;
        }
    };
}

#endif
