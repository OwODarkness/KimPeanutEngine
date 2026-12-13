#pragma once

#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace kpengine::resource
{
    inline std::pair<std::string, std::string> SplitShaderDefine(const std::string &define)
    {
        const size_t sep = define.find_first_of(" \t=");
        const size_t start = define.find_first_not_of(" \t=", sep);
        return {define.substr(0, sep), start == std::string::npos ? "1" : define.substr(start)};
    }

    // shaderc's SPIR-V preprocessor rejects ES 3.00. Leave expansion to WebGL.
    inline bool PrepareWebGL2Source(std::string &source, std::span<const std::string> defines)
    {
        constexpr std::string_view version = "#version 300 es";
        constexpr std::string_view marker = "// kp: webgl2";
        size_t line = source.find('\n');
        if (line == std::string::npos || source.find_first_not_of(" \r\n\t", line) == std::string::npos)
            return false;
        const std::string_view first(source.data(), source.find_first_of("\r\n"));
        const size_t marker_end = source.find_first_of("\r\n", line + 1);
        const bool portable = (first == "#version 450" || first == "#version 460") &&
            std::string_view(source).substr(line + 1, marker_end - line - 1) == marker;
        if (first != version && !portable) return false;
        std::string prefix;
        for (const auto &define : defines)
        {
            const auto [name, value] = SplitShaderDefine(define);
            if (name.empty() || define.find_first_of("\r\n") != std::string::npos) return false;
            prefix += "#define " + name + " " + value + "\n";
        }
        if (portable)
        {
            const size_t first_size = first.size();
            source.replace(0, first_size, version);
            line = source.find('\n');
            prefix += R"(precision highp float;
precision highp int;
precision highp sampler2D;

uvec4 kp_load_storage_vec4(highp usampler2D data, uvec2 words, uint row) {
    if (row >= (words.y + 3u) / 4u) return uvec4(0);
    uint texel = words.x / 4u + row;
    uint width = uint(textureSize(data, 0).x);
    uvec4 value = texelFetch(data, ivec2(texel % width, texel / width), 0);
    uint remaining = words.y - row * 4u;
    return uvec4(value.x, remaining > 1u ? value.y : 0u,
                 remaining > 2u ? value.z : 0u, remaining > 3u ? value.w : 0u);
}

uint kp_load_storage_word(highp usampler2D data, uvec2 words, uint word) {
    return kp_load_storage_vec4(data, words, word / 4u)[word % 4u];
}
#line 2
)";
        }
        source.insert(line + 1, prefix);
        return true;
    }
}
