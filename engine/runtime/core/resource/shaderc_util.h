#ifndef KPENGINE_RUNTIME_RESOURCE_SHADERC_UTIL_H
#define KPENGINE_RUNTIME_RESOURCE_SHADERC_UTIL_H

#include <shaderc/shaderc.hpp>
#include <span>
#include <string>
#include <vector>
#include "base/graphics_type.h"
#include "shader_defines.h"

namespace kpengine::resource
{
    // Map the engine's ShaderStage to the shaderc shader kind for a source.
    inline shaderc_shader_kind MatchShaderKind(ShaderStage stage)
    {
        switch (stage)
        {
        case ShaderStage::SHADER_STAGE_VERTEX:
            return shaderc_vertex_shader;
        case ShaderStage::SHADER_STAGE_FRAGMENT:
            return shaderc_fragment_shader;
        case ShaderStage::SHADER_STAGE_GEOMETRY:
            return shaderc_geometry_shader;
        case ShaderStage::SHADER_STAGE_COMPUTE:
            return shaderc_compute_shader;
        case ShaderStage::SHADER_STAGE_RAYGEN:
            return shaderc_raygen_shader;
        case ShaderStage::SHADER_STAGE_MISS:
        case ShaderStage::SHADER_STAGE_VISIBILITY_MISS:
            return shaderc_miss_shader;
        case ShaderStage::SHADER_STAGE_CLOSEST_HIT:
            return shaderc_closesthit_shader;
        default:
            return shaderc_miss_shader;
        }
    }

    // Lay the per-shader macros ("NAME" or "NAME VALUE") onto shared options, so
    // the same options object can be copied per compile without leaking macros.
    inline void AddMacroDefinitions(
        shaderc::CompileOptions &options, std::span<const std::string> defines)
    {
        for (const auto &define : defines)
        {
            const auto [name, value] = SplitShaderDefine(define);
            options.AddMacroDefinition(name, value);
        }
    }
}

#endif
