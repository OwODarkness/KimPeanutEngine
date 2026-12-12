#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include <nlohmann/json_fwd.hpp>

namespace kpengine::render
{
    // ROI and returned pixel coordinates use a top-left origin for either native row order.
    nlohmann::json MeasureShaderLabGi(std::span<const uint8_t> rgba16f, uint32_t width, uint32_t height,
                                     const std::array<uint32_t, 4> &roi, bool bottom_up);

    nlohmann::json CompareShaderLabAo(std::span<const uint8_t> reference,
                                      std::span<const uint8_t> candidate,
                                      std::span<const float> depth,
                                      uint32_t width, uint32_t height);

    nlohmann::json ShaderLabTiming(std::span<const double> cpu_ms,
                                   std::span<const double> gpu_ms, uint32_t expected);

    // Only reuse A/A spread from a complete benchmark of this frozen fixture.
    void FinalizeShaderLabComparison(nlohmann::json &report,
                                     std::optional<double> control_floor_ms = std::nullopt);
}
