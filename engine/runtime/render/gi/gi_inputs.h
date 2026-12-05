#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include "math/math_header.h"

namespace kpengine::render
{
    enum class RealtimeGiMode : uint8_t { Off, Ssgi, ScreenProbes, WorldIrradiance };

    struct GiInputSettings
    {
        RealtimeGiMode requested = RealtimeGiMode::Off;
        uint32_t rays = 8, steps = 64, history_samples = 16;
        float distance = 8.0f;
    };

    // A native estimator consumer must explicitly admit the requested mode.
    inline constexpr RealtimeGiMode ResolveGiMode(const GiInputSettings &settings, bool ssgi_available = false, bool probes_available = false, bool world_available = false) noexcept
    {
        if (settings.requested == RealtimeGiMode::WorldIrradiance)
            return world_available ? RealtimeGiMode::WorldIrradiance : probes_available ? RealtimeGiMode::ScreenProbes : RealtimeGiMode::Off;
        if (probes_available && settings.requested == RealtimeGiMode::ScreenProbes) return RealtimeGiMode::ScreenProbes;
        return ssgi_available && settings.requested == RealtimeGiMode::Ssgi ? RealtimeGiMode::Ssgi : RealtimeGiMode::Off;
    }

    inline Vector3f GiDiffuseReflectance(Vector3f albedo, float metallic) noexcept
    {
        metallic = std::clamp(metallic, 0.0f, 1.0f);
        const auto component = [metallic](float value) {
            value = std::max(value, 0.0f);
            const float f0 = 0.04f * (1.0f - metallic) + value * metallic;
            return (1.0f - f0) * (1.0f - metallic) * value;
        };
        return {component(albedo.x_), component(albedo.y_), component(albedo.z_)};
    }

    inline Vector3f ComposeGiIrradiance(Vector3f beauty, Vector3f fallback_diffuse,
        Vector3f albedo, float metallic, Vector3f irradiance, float confidence) noexcept
    {
        const float weight = std::isfinite(confidence) ? std::clamp(confidence, 0.0f, 1.0f) : 0.0f;
        if (weight == 0.0f) return beauty;
        constexpr float pi = 3.14159265358979323846f;
        const Vector3f rho = GiDiffuseReflectance(albedo, metallic);
        return beauty + Vector3f{
            rho.x_ * std::max(0.0f, irradiance.x_) / pi - fallback_diffuse.x_,
            rho.y_ * std::max(0.0f, irradiance.y_) / pi - fallback_diffuse.y_,
            rho.z_ * std::max(0.0f, irradiance.z_) / pi - fallback_diffuse.z_} * weight;
    }
}
