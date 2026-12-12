#pragma once

#include <span>
#include <string>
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
        constexpr auto version = "#version 300 es";
        const size_t line = source.find('\n');
        if (line == std::string::npos || source.substr(0, source.find_first_of("\r\n")) != version ||
            source.find_first_not_of(" \r\n\t", line) == std::string::npos)
            return false;
        std::string prefix;
        for (const auto &define : defines)
        {
            const auto [name, value] = SplitShaderDefine(define);
            if (name.empty() || define.find_first_of("\r\n") != std::string::npos) return false;
            prefix += "#define " + name + " " + value + "\n";
        }
        source.insert(line + 1, prefix);
        return true;
    }
}
