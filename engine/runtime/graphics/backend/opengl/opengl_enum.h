#ifndef KPENGINE_RUNTIME_GRAPHICS_OPENGL_ENUM_H
#define KPENGINE_RUNTIME_GRAPHICS_OPENGL_ENUM_H

#include <glad/glad.h>
#include "common/enum.h"
#include "base/graphics_type.h"

namespace kpengine::graphics
{
    // These S3TC tokens are not present in the checked-in core GL header on
    // every loader configuration, but are stable extension values.
    constexpr GLenum kCompressedRgbaS3tcDxt5 = 0x83F3;
    constexpr GLenum kCompressedSrgbAlphaS3tcDxt5 = 0x8C4F;

    inline GLenum ConvertToOpenglTextureInternalFormat(TextureFormat format)
    {
        switch (format)
        {
        case TextureFormat::TEXTURE_FORMAT_R8_UNORM:
            return GL_R8;
        case TextureFormat::TEXTURE_FORMAT_RG8_UNORM:
            return GL_RG8;
        case TextureFormat::TEXTURE_FORMAT_RGB8_UNORM:
            return GL_RGB8;
        case TextureFormat::TEXTURE_FORMAT_RGB8_SRGB:
            return GL_SRGB8;
        case TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM:
            return GL_RGBA8;
        case TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB:
            return GL_SRGB8_ALPHA8;
        case TextureFormat::TEXTURE_FORMAT_RG32F:
            return GL_RG32F;
        case TextureFormat::TEXTURE_FORMAT_RGBA16F:
            return GL_RGBA16F;
        case TextureFormat::TEXTURE_FORMAT_BC4_UNORM:
            return GL_COMPRESSED_RED_RGTC1;
        case TextureFormat::TEXTURE_FORMAT_BC5_UNORM:
            return GL_COMPRESSED_RG_RGTC2;
        case TextureFormat::TEXTURE_FORMAT_BC3_UNORM:
            return kCompressedRgbaS3tcDxt5;
        case TextureFormat::TEXTURE_FORMAT_BC3_SRGB:
            return kCompressedSrgbAlphaS3tcDxt5;
        case TextureFormat::TEXTURE_FORMAT_D24S8:
            return GL_DEPTH24_STENCIL8;
        case TextureFormat::TEXTURE_FORMAT_D32:
            return GL_DEPTH_COMPONENT32;
        default:
            return 0;
        }
    }

    inline void ConvertToOpenglVertexFormat(VertexFormat format, GLint &size, GLenum &type)
    {
        switch (format)
        {
        case VertexFormat::VERTEX_FORMAT_ONE_INT:
            size = 1;
            type = GL_INT;
            break;
        case VertexFormat::VERTEX_FORMAT_TWO_INTS:
            size = 2;
            type = GL_INT;
            break;
        case VertexFormat::VERTEX_FORMAT_THREE_INTS:
            size = 3;
            type = GL_INT;
            break;
        case VertexFormat::VERTEX_FORMAT_FOUR_INTS:
            size = 4;
            type = GL_INT;
            break;
        case VertexFormat::VERTEX_FORMAT_ONE_FLOAT:
            size = 1;
            type = GL_FLOAT;
            break;
        case VertexFormat::VERTEX_FORMAT_TWO_FLOATS:
            size = 2;
            type = GL_FLOAT;
            break;
        case VertexFormat::VERTEX_FORMAT_THREE_FLOATS:
            size = 3;
            type = GL_FLOAT;
            break;
        case VertexFormat::VERTEX_FORMAT_FOUR_FLOATS:
            size = 4;
            type = GL_FLOAT;
            break;
        default:
            break;
        }
    }

    inline GLenum ConvertToOpenglTextureUploadFormat(TextureFormat format)
    {
        switch (format)
        {
        case TextureFormat::TEXTURE_FORMAT_R8_UNORM:
            return GL_RED;
        case TextureFormat::TEXTURE_FORMAT_RG8_UNORM:
        case TextureFormat::TEXTURE_FORMAT_RG32F:
            return GL_RG;
        case TextureFormat::TEXTURE_FORMAT_RGB8_UNORM:
        case TextureFormat::TEXTURE_FORMAT_RGB8_SRGB:
            return GL_RGB;
        case TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM:
        case TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB:
        case TextureFormat::TEXTURE_FORMAT_RGBA16F:
            return GL_RGBA;
        case TextureFormat::TEXTURE_FORMAT_BC4_UNORM:
        case TextureFormat::TEXTURE_FORMAT_BC5_UNORM:
        case TextureFormat::TEXTURE_FORMAT_BC3_UNORM:
        case TextureFormat::TEXTURE_FORMAT_BC3_SRGB:
            return 0;
        case TextureFormat::TEXTURE_FORMAT_D24S8:
            return GL_DEPTH_STENCIL;
        case TextureFormat::TEXTURE_FORMAT_D32:
            return GL_DEPTH_COMPONENT;
        default:
            return 0;
        }
    }

    inline GLenum ConvertToOpenglTextureUploadType(TextureFormat format)
    {
        switch (format)
        {
        case TextureFormat::TEXTURE_FORMAT_R8_UNORM:
        case TextureFormat::TEXTURE_FORMAT_RG8_UNORM:
        case TextureFormat::TEXTURE_FORMAT_RGB8_UNORM:
        case TextureFormat::TEXTURE_FORMAT_RGB8_SRGB:
        case TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM:
        case TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB:
            return GL_UNSIGNED_BYTE;

        case TextureFormat::TEXTURE_FORMAT_RG32F:
            return GL_FLOAT;
        case TextureFormat::TEXTURE_FORMAT_RGBA16F:
            return GL_HALF_FLOAT;
        case TextureFormat::TEXTURE_FORMAT_BC4_UNORM:
        case TextureFormat::TEXTURE_FORMAT_BC5_UNORM:
        case TextureFormat::TEXTURE_FORMAT_BC3_UNORM:
        case TextureFormat::TEXTURE_FORMAT_BC3_SRGB:
            return 0;

        case TextureFormat::TEXTURE_FORMAT_D24S8:
            return GL_UNSIGNED_INT_24_8;
        case TextureFormat::TEXTURE_FORMAT_D32:
            return GL_FLOAT;
        default:
            return 0;
        }
    }

    inline GLenum ConvertToOpenglTextureType(TextureType type)
    {
        switch (type)
        {
        case TextureType::TEXTURE_TYPE_1D:
            return GL_TEXTURE_1D;
        case TextureType::TEXTURE_TYPE_2D:
            return GL_TEXTURE_2D;
        case TextureType::TEXTURE_TYPE_3D:
            return GL_TEXTURE_3D;
        case TextureType::TEXTURE_TYPE_1D_ARRAY:
            return GL_TEXTURE_1D_ARRAY;
        case TextureType::TEXTURE_TYPE_2D_ARRAY:
            return GL_TEXTURE_2D_ARRAY;
        case TextureType::TEXTURE_TYPE_CUBE:
            return GL_TEXTURE_CUBE_MAP;
        case TextureType::TEXTURE_TYPE_CUBE_ARRAY:
            return GL_TEXTURE_CUBE_MAP_ARRAY;
        default:
            return 0;
        }
    }

    struct GLTextureUsage
    {
        bool is_color_attachment = false;
        bool is_depthstencil_attachment = false;
        bool is_sample = false;
        bool is_storage = false; // image load/store
    };

    inline GLTextureUsage ConvertToOpenglTextureUsageTo(TextureUsage usage)
    {
        GLTextureUsage result;
        if ((uint32_t)usage & (uint32_t)TextureUsage::TEXTURE_USAGE_SAMPLE)
            result.is_sample = true;

        if ((uint32_t)usage & (uint32_t)TextureUsage::TEXTURE_USAGE_COLOR_ATTACHMENT)
            result.is_color_attachment = true;

        if ((uint32_t)usage & (uint32_t)TextureUsage::TEXTURE_USAGE_DEPTHSTENCIL_ATTACHMENT)
            result.is_depthstencil_attachment = true;

        if ((uint32_t)usage & (uint32_t)TextureUsage::TEXTURE_USAGE_STORAGE)
            result.is_storage = true;

        return result;
    }

    inline GLenum ConvertToOpenglPrimitiveTopology(PrimitiveTopologyType topology_type)
    {
        switch (topology_type)
        {
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_POINT_LIST:
            return GL_POINTS;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_LINE_LIST:
            return GL_LINES;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_LINE_STRIP:
            return GL_LINE_STRIP;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST:
            return GL_TRIANGLES;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP:
            return GL_TRIANGLE_STRIP;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_TRIANGLE_FAN:
            return GL_TRIANGLE_FAN;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_LINE_LIST_ADJACENCY:
            return GL_LINES_ADJACENCY;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_LINE_STRIP_ADJACENCY:
            return GL_LINE_STRIP_ADJACENCY;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_ADJACENCY:
            return GL_TRIANGLES_ADJACENCY;
        case PrimitiveTopologyType::PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_ADJACENCY:
            return GL_TRIANGLE_STRIP_ADJACENCY;
        default:
            return GL_TRIANGLES;
        }
    }

    inline GLenum ConvertToOpenglPolygonMode(PolygonMode mode)
    {
        switch (mode)
        {
        case PolygonMode::POLYGON_MODE_FILL:
            return GL_FILL;
        case PolygonMode::POLYGON_MODE_LINE:
            return GL_LINE;
        case PolygonMode::POLYGON_MODE_POINT:
            return GL_POINT;
        default:
            return GL_FILL;
        }
    }

    inline GLenum ConvertToOpenglFrontFaceMode(FrontFace mode)
    {
        switch (mode)
        {
        case FrontFace::FRONT_FACE_CLOCKWISE:
            return GL_CW;
        case FrontFace::FRONT_FACE_COUNTER_CLOCKWISE:
            return GL_CCW;
        default:
            return GL_CW;
        }
    }

    inline GLenum ConvertTooPENGLCullMode(CullMode mode)
    {
        switch (mode)
        {
        case CullMode::CULL_MODE_NONE:
            return GL_NONE;
        case CullMode::CULL_MODE_FRONT:
            return GL_FRONT;
        case CullMode::CULL_MODE_BACK:
            return GL_BACK;
        case CullMode::CULL_MODE_FRONT_AND_BACK:
            return GL_FRONT_AND_BACK;
        default:
            return GL_BACK;
        }
    }

    inline GLenum ConvertToOpenglBlendFactor(BlendFactor factor)
    {
        switch (factor)
        {
        case BlendFactor::BLEND_FACTOR_ZERO:
            return GL_ZERO;
        case BlendFactor::BLEND_FACTOR_ONE:
            return GL_ONE;
        case BlendFactor::BLEND_FACTOR_SRC_COLOR:
            return GL_SRC_COLOR;
        case BlendFactor::BLEND_FACTOR_ONE_MINUS_SRC_COLOR:
            return GL_ONE_MINUS_SRC_COLOR;
        case BlendFactor::BLEND_FACTOR_DST_COLOR:
            return GL_DST_COLOR;
        case BlendFactor::BLEND_FACTOR_ONE_MINUS_DST_COLOR:
            return GL_ONE_MINUS_DST_COLOR;
        case BlendFactor::BLEND_FACTOR_SRC_ALPHA:
            return GL_SRC_ALPHA;
        case BlendFactor::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA:
            return GL_ONE_MINUS_SRC_ALPHA;
        case BlendFactor::BLEND_FACTOR_DST_ALPHA:
            return GL_DST_ALPHA;
        case BlendFactor::BLEND_FACTOR_ONE_MINUS_DST_ALPHA:
            return GL_ONE_MINUS_DST_ALPHA;
        case BlendFactor::BLEND_FACTOR_CONSTANT_COLOR:
            return GL_CONSTANT_COLOR;
        case BlendFactor::BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR:
            return GL_ONE_MINUS_CONSTANT_COLOR;
        case BlendFactor::BLEND_FACTOR_CONSTANT_ALPHA:
            return GL_CONSTANT_ALPHA;
        case BlendFactor::BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA:
            return GL_ONE_MINUS_CONSTANT_ALPHA;
        }
        return GL_ONE;
    }

    inline GLenum ConvertToOpenglBlendOp(BlendOp op)
    {
        switch (op)
        {
        case BlendOp::BLEND_OP_ADD:
            return GL_FUNC_ADD;
        case BlendOp::BLEND_OP_SUBTRACT:
            return GL_FUNC_SUBTRACT;
        case BlendOp::BLEND_OP_REVERSE_SUBTRACT:
            return GL_FUNC_REVERSE_SUBTRACT;
        case BlendOp::BLEND_OP_MIN:
            return GL_MIN;
        case BlendOp::BLEND_OP_MAX:
            return GL_MAX;
        }
        return GL_FUNC_ADD;
    }

    inline GLenum ConvertToOpenglSamplerFilter(SamplerFilterType filter)
    {
        switch (filter)
        {
        case SamplerFilterType::SAMPLER_FILTER_LINEAR:
            return GL_LINEAR;
        case SamplerFilterType::SAMPLER_FILTER_NEAREST:
            return GL_NEAREST;
        default:
            return GL_LINEAR;
        }
    }

    inline GLenum ConvertToOpenglSamplerAddressMode(SamplerAddressMode mode)
    {
        switch (mode)
        {
        case SamplerAddressMode::SAMPLER_ADDRESS_MODE_REPEAT:
            return GL_REPEAT;
        case SamplerAddressMode::SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT:
            return GL_MIRRORED_REPEAT;
        case SamplerAddressMode::SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE:
            return GL_CLAMP_TO_EDGE;
        case SamplerAddressMode::SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE:
            return GL_MIRROR_CLAMP_TO_EDGE;
        case SamplerAddressMode::SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER:
            return GL_CLAMP_TO_BORDER;
        default:
            return GL_REPEAT;
        }
    }

    inline GLenum ConvertToOpenglSampleMinFilter(SamplerFilterType filter, SamplerMipmapMode mode)
    {
        if (mode == SamplerMipmapMode::SAMPLER_MIPMAP_MODE_LINEAR && filter == SamplerFilterType::SAMPLER_FILTER_LINEAR)
        {
            return GL_LINEAR_MIPMAP_LINEAR;
        }
        else if (mode == SamplerMipmapMode::SAMPLER_MIPMAP_MODE_NEAREST && filter == SamplerFilterType::SAMPLER_FILTER_NEAREST)
        {
            return GL_NEAREST_MIPMAP_NEAREST;
        }
        else
        {
            return ConvertToOpenglSamplerFilter(filter);
        }
    }

}

#endif
