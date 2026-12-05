#pragma once
#include <cmath>
#include <cstdint>
#include "hierarchical_depth.h"

namespace kpengine::render
{
    enum class SsgiRayOutcome : uint8_t
    { InvalidReceiver, Hit, LeftViewport, NearPlane, DistanceLimit, StepLimit, EmptyScreen, Backface, InvalidRay };

    struct ScreenSpaceGiSettings
    {
        uint32_t rays = 8, steps = 64;
        float distance = 8.f;
        bool reference_traversal = false, enabled = true;
        uint32_t phase = 0;
        bool Valid() const noexcept
        { return rays && rays <= 32 && steps && steps <= 256 && std::isfinite(distance) && distance >= .01f && distance <= 1000.f; }
        static uint64_t PayloadBytes(uint32_t width, uint32_t height) noexcept
        {
            if (!HierarchicalDepth::SupportedExtent(width, height)) return 0;
            return uint64_t{(width + 1) / 2} * ((height + 1) / 2) * 40 + uint64_t{width} * height * 8;
        }
        static float OriginBias(float depth) noexcept { return std::min(.05f, std::max(.01f, .001f * depth)); }
        static float Thickness(float depth) noexcept { return std::min(.10f, std::max(.02f, .002f * depth)); }
    };
}
