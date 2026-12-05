#include "screen_probe_gather.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace kpengine::render
{
    std::array<uint32_t, 2> ScreenProbeLayout::Extent(ScreenProbeTarget target) const noexcept
    {
        if (!Valid()) return {};
        switch (target)
        {
        case ScreenProbeTarget::Anchors: return {Columns(), Rows()};
        case ScreenProbeTarget::Radiance:
        case ScreenProbeTarget::Filtered: return {Columns() * DirectionSize, Rows() * DirectionSize};
        case ScreenProbeTarget::Coefficients: return {Columns() * CoefficientWidth, Rows() * CoefficientHeight};
        case ScreenProbeTarget::Mask: return {(width + 1) / 2, (height + 1) / 2};
        default: return {};
        }
    }

    uint64_t ScreenProbeLayout::PayloadBytes() const noexcept
    {
        if (!Valid()) return 0;
        return ProbeCount() * (12 + DirectionCount * 24 + 12 * 8) + uint64_t{(width + 1) / 2} * ((height + 1) / 2);
    }

    uint64_t ScreenProbeLayout::RayCapacity(uint32_t fallback_rays) const noexcept
    {
        if (!Valid() || fallback_rays > 32) return 0;
        return ProbeCount() * DirectionCount + uint64_t{(width + 1) / 2} * ((height + 1) / 2) * fallback_rays;
    }

    std::array<int32_t, 2> ScreenProbeLayout::WrapDirection(int32_t x, int32_t y) noexcept
    {
        constexpr int32_t size = DirectionSize;
        if (x < 0) { x = -x - 1; y = size - 1 - y; }
        else if (x >= size) { x = 2 * size - x - 1; y = size - 1 - y; }
        if (y < 0) { y = -y - 1; x = size - 1 - x; }
        else if (y >= size) { y = 2 * size - y - 1; x = size - 1 - x; }
        return {x, y};
    }

    Vector3f DecodeProbeOctahedron(float x, float y) noexcept
    {
        Vector3f value{x, y, 1.f - std::abs(x) - std::abs(y)};
        if (value.z_ < 0)
        {
            value.x_ = (1 - std::abs(y)) * (x >= 0 ? 1.f : -1.f);
            value.y_ = (1 - std::abs(x)) * (y >= 0 ? 1.f : -1.f);
        }
        return value.GetSafetyNormalize();
    }

    std::array<float, 9> ProbeShBasis(Vector3f n) noexcept
    {
        return {.2820947918f, .4886025119f * n.y_, .4886025119f * n.z_, .4886025119f * n.x_,
            1.0925484306f * n.x_ * n.y_, 1.0925484306f * n.y_ * n.z_,
            .3153915653f * (3 * n.z_ * n.z_ - 1), 1.0925484306f * n.x_ * n.z_,
            .5462742153f * (n.x_ * n.x_ - n.y_ * n.y_)};
    }

    float ProbeCosineBand(uint32_t coefficient) noexcept
    {
        constexpr auto pi = std::numbers::pi_v<float>;
        return coefficient == 0 ? pi : coefficient < 4 ? 2 * pi / 3 : pi / 4;
    }

    ScreenProbeDirections MakeScreenProbeDirections(uint32_t submitted_phase)
    {
        static const auto canonical = [] {
            constexpr auto size = ScreenProbeLayout::DirectionSize;
            std::array<Vector4f, ScreenProbeLayout::DirectionCount> result{};
            double total = 0;
            for (uint32_t y = 0; y < size; ++y) for (uint32_t x = 0; x < size; ++x)
            {
                double weight = 0;
                for (uint32_t sy = 0; sy < 8; ++sy) for (uint32_t sx = 0; sx < 8; ++sx)
                {
                    const double u = 2 * (double(x) + (double(sx) + .5) / 8) / size - 1;
                    const double v = 2 * (double(y) + (double(sy) + .5) / 8) / size - 1;
                    double px = u, py = v;
                    const double pz = 1 - std::abs(u) - std::abs(v);
                    if (pz < 0) { px = (1 - std::abs(v)) * (u >= 0 ? 1 : -1); py = (1 - std::abs(u)) * (v >= 0 ? 1 : -1); }
                    weight += 1 / std::pow(px * px + py * py + pz * pz, 1.5);
                }
                weight *= 4.0 / (64 * size * size);
                const auto direction = DecodeProbeOctahedron(2 * (float(x) + .5f) / size - 1, 2 * (float(y) + .5f) / size - 1);
                result[y * size + x] = {direction, static_cast<float>(weight)}; total += weight;
            }
            for (auto &sample : result) sample.w_ *= static_cast<float>(4 * std::numbers::pi / total);
            return result;
        }();
        const float phase = float(submitted_phase % 1024);
        const float azimuth = 2 * std::numbers::pi_v<float> * std::fmod(phase * .61803398875f, 1.f);
        const float tilt = 2 * std::numbers::pi_v<float> * std::fmod(phase * .41421356237f, 1.f);
        const float ca = std::cos(azimuth), sa = std::sin(azimuth), ct = std::cos(tilt), st = std::sin(tilt);
        ScreenProbeDirections result;
        std::array<double, 9> normalization{};
        for (uint32_t i = 0; i < ScreenProbeLayout::DirectionCount; ++i)
        {
            const auto &base = canonical[i];
            const Vector3f tilted{ct * base.x_ + st * base.z_, base.y_, -st * base.x_ + ct * base.z_};
            const Vector3f direction{ca * tilted.x_ - sa * tilted.y_, sa * tilted.x_ + ca * tilted.y_, tilted.z_};
            result.samples[i] = {direction, base.w_};
            const auto basis = ProbeShBasis(direction);
            for (uint32_t j = 0; j < 9; ++j) normalization[j] += double(basis[j]) * base.w_;
        }
        for (uint32_t j = 0; j < 9; ++j) result.normalization[j / 4][j % 4] = static_cast<float>(normalization[j]);
        return result;
    }

    bool CompatibleScreenProbe(float normal_dot, float plane_distance, float distance, float depth, bool identity_matches) noexcept
    {
        return identity_matches && std::isfinite(normal_dot) && std::isfinite(plane_distance) &&
            std::isfinite(distance) && std::isfinite(depth) && depth > 0 && normal_dot >= .95f &&
            std::abs(plane_distance) <= std::min(.1f, std::max(.02f, depth * .002f)) &&
            distance <= std::min(1.f, std::max(.05f, depth * .04f));
    }
}
