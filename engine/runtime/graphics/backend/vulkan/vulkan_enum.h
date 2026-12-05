#ifndef KPENGINE_RUNTIME_GRAPHICS_VULKAN_ENUM_H
#define KPENGINE_RUNTIME_GRAPHICS_VULKAN_ENUM_H

#include <vulkan/vulkan.h>
#include "common/enum.h"
#include "base/graphics_type.h"
namespace kpengine::graphics
{
    inline VkFormat ConvertToVulkanTextureFormat(TextureFormat format)
    {
        switch (format)
        {
        case TextureFormat::TEXTURE_FORMAT_R8_UNORM:
            return VK_FORMAT_R8_UNORM;
        case TextureFormat::TEXTURE_FORMAT_R8_SRGB:
            return VK_FORMAT_R8_SRGB;
        case TextureFormat::TEXTURE_FORMAT_RG8_UNORM:
            return VK_FORMAT_R8G8_UNORM;
        case TextureFormat::TEXTURE_FORMAT_RG8_SRGB:
            return VK_FORMAT_R8G8_SRGB;
        case TextureFormat::TEXTURE_FORMAT_RGB8_UNORM:
            return VK_FORMAT_R8G8B8_UNORM;
        case TextureFormat::TEXTURE_FORMAT_RGB8_SRGB:
            return VK_FORMAT_R8G8B8_SRGB;
        case TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM:
            return VK_FORMAT_R8G8B8A8_UNORM;
        case TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB:
            return VK_FORMAT_R8G8B8A8_SRGB;
        case TextureFormat::TEXTURE_FORMAT_BGRA8_UNORM:
            return VK_FORMAT_B8G8R8A8_UNORM;
        case TextureFormat::TEXTURE_FORMAT_RG32F:
            return VK_FORMAT_R32G32_SFLOAT;
        case TextureFormat::TEXTURE_FORMAT_RGBA16F:
            return VK_FORMAT_R16G16B16A16_SFLOAT;
        case TextureFormat::TEXTURE_FORMAT_BC4_UNORM:
            return VK_FORMAT_BC4_UNORM_BLOCK;
        case TextureFormat::TEXTURE_FORMAT_BC5_UNORM:
            return VK_FORMAT_BC5_UNORM_BLOCK;
        case TextureFormat::TEXTURE_FORMAT_BC3_UNORM:
            return VK_FORMAT_BC3_UNORM_BLOCK;
        case TextureFormat::TEXTURE_FORMAT_BC3_SRGB:
            return VK_FORMAT_BC3_SRGB_BLOCK;
        case TextureFormat::TEXTURE_FORMAT_D24S8:
            return VK_FORMAT_D24_UNORM_S8_UINT;
        case TextureFormat::TEXTURE_FORMAT_D32:
            return VK_FORMAT_D32_SFLOAT;

        default:
            return VK_FORMAT_UNDEFINED;
        }
    }

inline TextureFormat ConvertFromVulkanTextureFormat(VkFormat format)
{
    switch (format)
    {
    case VK_FORMAT_R8_UNORM:
        return TextureFormat::TEXTURE_FORMAT_R8_UNORM;
    case VK_FORMAT_R8_SRGB:
        return TextureFormat::TEXTURE_FORMAT_R8_SRGB;
    case VK_FORMAT_R8G8_UNORM:
        return TextureFormat::TEXTURE_FORMAT_RG8_UNORM;
    case VK_FORMAT_R8G8_SRGB:
        return TextureFormat::TEXTURE_FORMAT_RG8_SRGB;
    case VK_FORMAT_R8G8B8_UNORM:
        return TextureFormat::TEXTURE_FORMAT_RGB8_UNORM;
    case VK_FORMAT_R8G8B8_SRGB:
        return TextureFormat::TEXTURE_FORMAT_RGB8_SRGB;
    case VK_FORMAT_R8G8B8A8_UNORM:
        return TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM;
    case VK_FORMAT_R8G8B8A8_SRGB:
        return TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB;
    case VK_FORMAT_B8G8R8A8_UNORM:
        return TextureFormat::TEXTURE_FORMAT_BGRA8_UNORM;
    case VK_FORMAT_R32G32_SFLOAT:
        return TextureFormat::TEXTURE_FORMAT_RG32F;
    case VK_FORMAT_R16G16B16A16_SFLOAT:
        return TextureFormat::TEXTURE_FORMAT_RGBA16F;
    case VK_FORMAT_BC4_UNORM_BLOCK:
        return TextureFormat::TEXTURE_FORMAT_BC4_UNORM;
    case VK_FORMAT_BC5_UNORM_BLOCK:
        return TextureFormat::TEXTURE_FORMAT_BC5_UNORM;
    case VK_FORMAT_BC3_UNORM_BLOCK:
        return TextureFormat::TEXTURE_FORMAT_BC3_UNORM;
    case VK_FORMAT_BC3_SRGB_BLOCK:
        return TextureFormat::TEXTURE_FORMAT_BC3_SRGB;
    case VK_FORMAT_D24_UNORM_S8_UINT:
        return TextureFormat::TEXTURE_FORMAT_D24S8;
    case VK_FORMAT_D32_SFLOAT:
        return TextureFormat::TEXTURE_FORMAT_D32;
    default:
        return TextureFormat::TEXTURE_FORMAT_UNKNOW; 
    }
}

    inline VkImageType ConvertToVulkanImageType(TextureType type)
    {
        switch (type)
        {
        case TextureType::TEXTURE_TYPE_1D:
        case TextureType::TEXTURE_TYPE_1D_ARRAY:
            return VK_IMAGE_TYPE_1D;
        case TextureType::TEXTURE_TYPE_2D:
        case TextureType::TEXTURE_TYPE_2D_ARRAY:
            return VK_IMAGE_TYPE_2D;
        case TextureType::TEXTURE_TYPE_3D:
        case TextureType::TEXTURE_TYPE_CUBE:
        case TextureType::TEXTURE_TYPE_CUBE_ARRAY:
            return VK_IMAGE_TYPE_3D;
        default:
            return VK_IMAGE_TYPE_MAX_ENUM;
        }
    }
    inline VkImageViewType ConvertToVulkanImageViewType(TextureType type)
    {
        switch (type)
        {
        case TextureType::TEXTURE_TYPE_1D:
            return VK_IMAGE_VIEW_TYPE_1D;
        case TextureType::TEXTURE_TYPE_2D:
            return VK_IMAGE_VIEW_TYPE_2D;
        case TextureType::TEXTURE_TYPE_3D:
            return VK_IMAGE_VIEW_TYPE_3D;
        case TextureType::TEXTURE_TYPE_1D_ARRAY:
            return VK_IMAGE_VIEW_TYPE_1D_ARRAY;
        case TextureType::TEXTURE_TYPE_2D_ARRAY:
            return VK_IMAGE_VIEW_TYPE_2D_ARRAY;
        case TextureType::TEXTURE_TYPE_CUBE:
            return VK_IMAGE_VIEW_TYPE_CUBE;
        case TextureType::TEXTURE_TYPE_CUBE_ARRAY:
            return VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
        default:
            return VK_IMAGE_VIEW_TYPE_MAX_ENUM;
        }
    }

    inline VkImageUsageFlags ConvertToVulkanTextureUsage(TextureUsage usage)
    {
        VkImageUsageFlags flags = 0;
        if ((uint32_t)usage & (uint32_t)TextureUsage::TEXTURE_USAGE_SAMPLE)
            flags |= VK_IMAGE_USAGE_SAMPLED_BIT;
        if ((uint32_t)usage & (uint32_t)TextureUsage::TEXTURE_USAGE_COLOR_ATTACHMENT)
            flags |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if ((uint32_t)usage & (uint32_t)TextureUsage::TEXTURE_USAGE_DEPTHSTENCIL_ATTACHMENT)
            flags |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        if ((uint32_t)usage & (uint32_t)TextureUsage::TEXTURE_USAGE_STORAGE)
            flags |= VK_IMAGE_USAGE_STORAGE_BIT;
        if ((uint32_t)usage & (uint32_t)TextureUsage::TEXTURE_USAGE_TRANSFER_SRC)
            flags |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if ((uint32_t)usage & (uint32_t)TextureUsage::TEXTURE_USAGE_TRANSFER_DST)
            flags |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        return flags;
    }

    inline VkSampleCountFlagBits ConvertToVulkanSampleCount(uint32_t sample_count)
    {
        switch (sample_count)
        {
        case 1:
            return VK_SAMPLE_COUNT_1_BIT;
        case 2:
            return VK_SAMPLE_COUNT_2_BIT;
        case 4:
            return VK_SAMPLE_COUNT_4_BIT;
        case 8:
            return VK_SAMPLE_COUNT_8_BIT;
        case 16:
            return VK_SAMPLE_COUNT_16_BIT;
        case 32:
            return VK_SAMPLE_COUNT_32_BIT;
        case 64:
            return VK_SAMPLE_COUNT_64_BIT;
        default:
            return VK_SAMPLE_COUNT_1_BIT;
        }
    }

    inline VkFormat ConvertToVulkanVertexFormat(VertexFormat format)
    {
        switch (format)
        {
        case VertexFormat::VERTEX_FORMAT_ONE_INT:
            return VK_FORMAT_R32_SINT;
        case VertexFormat::VERTEX_FORMAT_TWO_INTS:
            return VK_FORMAT_R32G32_SINT;
        case VertexFormat::VERTEX_FORMAT_THREE_INTS:
            return VK_FORMAT_R32G32B32_SINT;
        case VertexFormat::VERTEX_FORMAT_FOUR_INTS:
            return VK_FORMAT_R32G32B32A32_SINT;
        case VertexFormat::VERTEX_FORMAT_ONE_FLOAT:
            return VK_FORMAT_R32_SFLOAT;
        case VertexFormat::VERTEX_FORMAT_TWO_FLOATS:
            return VK_FORMAT_R32G32_SFLOAT;
        case VertexFormat::VERTEX_FORMAT_THREE_FLOATS:
            return VK_FORMAT_R32G32B32_SFLOAT;
        case VertexFormat::VERTEX_FORMAT_FOUR_FLOATS:
            return VK_FORMAT_R32G32B32A32_SFLOAT;
        default:
            return VK_FORMAT_R32G32B32_SFLOAT;
        }
    }

    inline VkPrimitiveTopology ConvertToVulkanPrimitiveTopology(PrimitiveTopologyType topology_type)
    {
        switch (topology_type)
        {
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_POINT_LIST:
            return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_LINE_LIST:
            return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_LINE_STRIP:
            return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST:
            return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP:
            return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_TRIANGLE_FAN:
            return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_LINE_LIST_ADJACENCY:
            return VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_LINE_STRIP_ADJACENCY:
            return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_ADJACENCY:
            return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_ADJACENCY:
            return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_PATCH_LIST:
            return VK_PRIMITIVE_TOPOLOGY_PATCH_LIST;
        default:
            return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
        }
    }

    inline VkCullModeFlags ConvertToVulkanCullMode(CullMode cull_mode)
    {
        switch (cull_mode)
        {
        case CullMode::CULL_MODE_NONE:
            return VK_CULL_MODE_NONE;
        case CullMode::CULL_MODE_FRONT:
            return VK_CULL_MODE_FRONT_BIT;
        case CullMode::CULL_MODE_BACK:
            return VK_CULL_MODE_BACK_BIT;
        case CullMode::CULL_MODE_FRONT_AND_BACK:
            return VK_CULL_MODE_FRONT_AND_BACK;
        default:
            return VK_CULL_MODE_BACK_BIT;
        }
    }

    inline VkFrontFace ConvertToVulkanFrontFace(FrontFace front_face)
    {
        // The Vulkan viewport translation uses a negative height to preserve
        // the common y-up clip-space orientation, so enum spellings map directly.
        switch (front_face)
        {
        case FrontFace::FRONT_FACE_CLOCKWISE:
            return VK_FRONT_FACE_CLOCKWISE;
        case FrontFace::FRONT_FACE_COUNTER_CLOCKWISE:
            return VK_FRONT_FACE_COUNTER_CLOCKWISE;
        default:
            return VK_FRONT_FACE_MAX_ENUM;
        }
    }

    inline VkPolygonMode ConvertToVulkanPolygonMode(PolygonMode polygon_mode)
    {
        switch (polygon_mode)
        {
        case PolygonMode::POLYGON_MODE_FILL:
            return VK_POLYGON_MODE_FILL;
        case PolygonMode::POLYGON_MODE_LINE:
            return VK_POLYGON_MODE_LINE;
        case PolygonMode::POLYGON_MODE_POINT:
            return VK_POLYGON_MODE_POINT;
        default:
            return VK_POLYGON_MODE_MAX_ENUM;
        }
    }

    inline VkBlendFactor ConvertToVulkanBlendFactor(BlendFactor factor)
    {
        switch (factor)
        {
        case BlendFactor::BLEND_FACTOR_ZERO:
            return VK_BLEND_FACTOR_ZERO;
        case BlendFactor::BLEND_FACTOR_ONE:
            return VK_BLEND_FACTOR_ONE;
        case BlendFactor::BLEND_FACTOR_SRC_COLOR:
            return VK_BLEND_FACTOR_SRC_COLOR;
        case BlendFactor::BLEND_FACTOR_ONE_MINUS_SRC_COLOR:
            return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
        case BlendFactor::BLEND_FACTOR_DST_COLOR:
            return VK_BLEND_FACTOR_DST_COLOR;
        case BlendFactor::BLEND_FACTOR_ONE_MINUS_DST_COLOR:
            return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
        case BlendFactor::BLEND_FACTOR_SRC_ALPHA:
            return VK_BLEND_FACTOR_SRC_ALPHA;
        case BlendFactor::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA:
            return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        case BlendFactor::BLEND_FACTOR_DST_ALPHA:
            return VK_BLEND_FACTOR_DST_ALPHA;
        case BlendFactor::BLEND_FACTOR_ONE_MINUS_DST_ALPHA:
            return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
        case BlendFactor::BLEND_FACTOR_CONSTANT_COLOR:
            return VK_BLEND_FACTOR_CONSTANT_COLOR;
        case BlendFactor::BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR:
            return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
        case BlendFactor::BLEND_FACTOR_CONSTANT_ALPHA:
            return VK_BLEND_FACTOR_CONSTANT_ALPHA;
        case BlendFactor::BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA:
            return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
        }
        return VK_BLEND_FACTOR_ONE;
    }

    inline VkBlendOp ConvertToVulkanBlendOp(BlendOp op)
    {
        switch (op)
        {
        case BlendOp::BLEND_OP_ADD:
            return VK_BLEND_OP_ADD;
        case BlendOp::BLEND_OP_SUBTRACT:
            return VK_BLEND_OP_SUBTRACT;
        case BlendOp::BLEND_OP_REVERSE_SUBTRACT:
            return VK_BLEND_OP_REVERSE_SUBTRACT;
        case BlendOp::BLEND_OP_MIN:
            return VK_BLEND_OP_MIN;
        case BlendOp::BLEND_OP_MAX:
            return VK_BLEND_OP_MAX;
        }
        return VK_BLEND_OP_ADD;
    }

    inline VkDescriptorType ConvertToVulkanDescriptorType(DescriptorType type)
    {
        switch (type)
        {
        case DescriptorType::DESCRIPTOR_TYPE_UNIFORM:
            return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        case DescriptorType::DESCRIPTOR_TYPE_UNIFORM_DYNAMIC:
            return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        case DescriptorType::DESCRIPTOR_TYPE_SAMPLER:
            return VK_DESCRIPTOR_TYPE_SAMPLER;
        case DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER:
            return VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        case DescriptorType::DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE:
            return VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
        case DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER:
            return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        case DescriptorType::DESCRIPTOR_TYPE_STORAGE_IMAGE:
            return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        default:
            return VK_DESCRIPTOR_TYPE_MAX_ENUM; // fallback / invalid
        }
    }

    inline VkShaderStageFlags ConvertToVulkanShaderStageFlags(ShaderStage stage)
    {
        switch (stage)
        {
        case ShaderStage::SHADER_STAGE_VERTEX:
            return VK_SHADER_STAGE_VERTEX_BIT;
        case ShaderStage::SHADER_STAGE_FRAGMENT:
            return VK_SHADER_STAGE_FRAGMENT_BIT;
        case ShaderStage::SHADER_STAGE_VERTEX_FRAGMENT:
            return VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        case ShaderStage::SHADER_STAGE_GEOMETRY:
            return VK_SHADER_STAGE_GEOMETRY_BIT;
        case ShaderStage::SHADER_STAGE_COMPUTE:
            return VK_SHADER_STAGE_COMPUTE_BIT;
        case ShaderStage::SHADER_STAGE_RAYGEN:
            return VK_SHADER_STAGE_RAYGEN_BIT_KHR;
        case ShaderStage::SHADER_STAGE_MISS:
        case ShaderStage::SHADER_STAGE_VISIBILITY_MISS:
            return VK_SHADER_STAGE_MISS_BIT_KHR;
        case ShaderStage::SHADER_STAGE_CLOSEST_HIT:
            return VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR;
        default:
            return 0;
        }
    }

    inline VkFilter ConvertToVulkanFilter(SamplerFilterType filter)
    {
        switch (filter)
        {
        case SamplerFilterType::SAMPLER_FILTER_LINEAR:
            return VK_FILTER_LINEAR;
        case SamplerFilterType::SAMPLER_FILTER_NEAREST:
            return VK_FILTER_NEAREST;
        default:
            return VK_FILTER_LINEAR;
        }
    }

    inline VkSamplerAddressMode ConvertToVulkanAddressMode(SamplerAddressMode mode)
    {
        switch (mode)
        {
        case SamplerAddressMode::SAMPLER_ADDRESS_MODE_REPEAT:
            return VK_SAMPLER_ADDRESS_MODE_REPEAT;
        case SamplerAddressMode::SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT:
            return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
        case SamplerAddressMode::SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE:
            return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        case SamplerAddressMode::SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE:
            return VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE;
        case SamplerAddressMode::SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER:
            return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        default:
            return VK_SAMPLER_ADDRESS_MODE_REPEAT;
        }
    }

    inline VkSamplerMipmapMode ConvertToVulkanMipmapMode(SamplerMipmapMode mode)
    {
        switch (mode)
        {
        case SamplerMipmapMode::None:
            return VK_SAMPLER_MIPMAP_MODE_NEAREST;
        case SamplerMipmapMode::SAMPLER_MIPMAP_MODE_LINEAR:
            return VK_SAMPLER_MIPMAP_MODE_LINEAR;
        case SamplerMipmapMode::SAMPLER_MIPMAP_MODE_NEAREST:
            return VK_SAMPLER_MIPMAP_MODE_NEAREST;
        default:
            return VK_SAMPLER_MIPMAP_MODE_MAX_ENUM;
        }
    }

    inline VkImageAspectFlags ConvertToVulkanImageAspect(ImageAspect aspect)
    {
        switch (aspect)
        {
        case ImageAspect::IMAGE_ASPECT_COLOR:
            return VK_IMAGE_ASPECT_COLOR_BIT;
        case ImageAspect::IMAGE_ASPECT_DEPTH:
            return VK_IMAGE_ASPECT_DEPTH_BIT;
        case ImageAspect::IMAGE_ASPECT_STENCIL:
            return VK_IMAGE_ASPECT_STENCIL_BIT;
        case ImageAspect::IMAGE_ASPECT_DEPTH_STENCIL:
            return VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
        default:
            return VK_IMAGE_ASPECT_NONE;
        }
    }
}

#endif
