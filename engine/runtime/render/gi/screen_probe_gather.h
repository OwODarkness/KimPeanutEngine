#pragma once

#include <array>
#include <cstdint>
#include "hierarchical_depth.h"
#include "math/math_header.h"

namespace kpengine::render
{
    enum class ScreenProbeTarget : uint8_t { Anchors, Radiance, Filtered, Coefficients, Mask, Count };
    enum class ScreenProbeStage : uint8_t { Place, Trace, Filter, Integrate, Gather, Mask, Count };

    struct ScreenProbeLayout
    {
        static constexpr uint32_t TileSize = 16, DirectionSize = 16;
        static constexpr uint32_t DirectionCount = DirectionSize * DirectionSize;
        static constexpr uint32_t CoefficientWidth = 4, CoefficientHeight = 3;
        uint32_t width = 0, height = 0;
        bool Valid() const noexcept { return HierarchicalDepth::SupportedExtent(width, height); }
        uint32_t Columns() const noexcept { return (width + TileSize - 1) / TileSize; }
        uint32_t Rows() const noexcept { return (height + TileSize - 1) / TileSize; }
        uint64_t ProbeCount() const noexcept { return Valid() ? uint64_t{Columns()} * Rows() : 0; }
        std::array<uint32_t, 2> Extent(ScreenProbeTarget target) const noexcept;
        uint64_t PayloadBytes() const noexcept;
        uint64_t RayCapacity(uint32_t fallback_rays) const noexcept;
        static std::array<int32_t, 2> WrapDirection(int32_t x, int32_t y) noexcept;
        static uint32_t EncodeReceiver(uint32_t x, uint32_t y) noexcept { return y * TileSize + x + 1; }
        static std::array<uint32_t, 2> DecodeReceiver(uint32_t code) noexcept
        { return {(code - 1) % TileSize, (code - 1) / TileSize}; }
    };

    struct ScreenProbeDirections
    {
        std::array<Vector4f, ScreenProbeLayout::DirectionCount> samples{};
        std::array<Vector4f, 3> normalization{};
    };

    Vector3f DecodeProbeOctahedron(float x, float y) noexcept;
    std::array<float, 9> ProbeShBasis(Vector3f direction) noexcept;
    float ProbeCosineBand(uint32_t coefficient) noexcept;
    ScreenProbeDirections MakeScreenProbeDirections(uint32_t submitted_phase);
    bool CompatibleScreenProbe(float normal_dot, float plane_distance, float distance,
        float view_depth, bool identity_matches) noexcept;
}
