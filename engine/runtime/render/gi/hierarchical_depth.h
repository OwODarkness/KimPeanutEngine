#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>
#include "graphics/backend/common/render_target.h"

namespace kpengine::render
{
    struct DepthInterval
    {
        float minimum = 1.f, maximum = 0.f;
        bool Valid() const noexcept
        { return std::isfinite(minimum) && std::isfinite(maximum) && minimum >= 0.f && maximum > 0.f && minimum <= maximum; }
    };

    class HierarchicalDepth final
    {
    public:
        static constexpr uint32_t MaxDimension = 4096, MaxLevels = 13;
        static bool SupportedExtent(uint32_t width, uint32_t height) noexcept
        { return width && height && width <= MaxDimension && height <= MaxDimension; }
        static uint32_t Dimension(uint32_t value, uint32_t level) noexcept
        { return level < MaxLevels ? (value + (1u << level) - 1) >> level : 0; }
        static uint32_t LevelCount(uint32_t width, uint32_t height) noexcept
        {
            if (!SupportedExtent(width, height)) return 0;
            uint32_t count = 1;
            while (width > 1 || height > 1)
            { width = (width + 1) / 2; height = (height + 1) / 2; ++count; }
            return count;
        }
        static uint64_t PayloadBytes(uint32_t width, uint32_t height) noexcept
        {
            uint64_t bytes = 0;
            for (uint32_t level = 0; level < LevelCount(width, height); ++level)
                bytes += uint64_t{Dimension(width, level)} * Dimension(height, level) * 8;
            return bytes;
        }
        static DepthInterval Surface(float depth) noexcept
        {
            if (!std::isfinite(depth) || depth <= 0.f) return {};
            return {std::nextafter(depth, 0.f),
                depth == std::numeric_limits<float>::max() ? depth : std::nextafter(depth, std::numeric_limits<float>::infinity())};
        }
        static std::vector<DepthInterval> Reduce(std::span<const DepthInterval> source, uint32_t width, uint32_t height)
        {
            if (!SupportedExtent(width, height) || source.size() != uint64_t{width} * height) return {};
            const uint32_t out_width = (width + 1) / 2, out_height = (height + 1) / 2;
            std::vector<DepthInterval> output(uint64_t{out_width} * out_height);
            for (uint32_t y = 0; y < out_height; ++y) for (uint32_t x = 0; x < out_width; ++x)
            {
                DepthInterval result;
                for (uint32_t dy = 0; dy < 2; ++dy) for (uint32_t dx = 0; dx < 2; ++dx)
                {
                    const uint32_t sx = x * 2 + dx, sy = y * 2 + dy;
                    if (sx >= width || sy >= height) continue;
                    const auto child = source[uint64_t{sy} * width + sx];
                    if (!child.Valid()) continue;
                    if (!result.Valid()) result = child;
                    else { result.minimum = std::min(result.minimum, child.minimum); result.maximum = std::max(result.maximum, child.maximum); }
                }
                output[uint64_t{y} * out_width + x] = result;
            }
            return output;
        }
    };
}
