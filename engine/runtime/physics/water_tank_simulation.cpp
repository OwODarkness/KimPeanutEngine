#include "water_tank_simulation.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kpengine::physics
{
    namespace
    {
        WaterStep SampleBody(double seconds, float dt)
        {
            const float time = static_cast<float>(seconds);
            constexpr float rest = 0.015f, peak = 0.42f, bottom = -0.24f;
            constexpr float apex_time = 5.66f;
            constexpr float fall_duration = static_cast<float>(WaterTankSimulation::kPeriod) - apex_time;
            constexpr float impact_speed = 2.0f * (peak - rest) / fall_duration;
            constexpr float immersion = 2.0f * (rest - bottom) / impact_speed;
            // Match velocity across the cycle boundary where the falling body enters the water.
            if (time < immersion)
            {
                const float u = 1.0f - time / immersion;
                return {seconds, dt, bottom + (rest - bottom) * u * u, -impact_speed * u};
            }
            const auto rebound = [seconds, time, dt](float begin, float end, float start, float finish) -> WaterStep
            {
                const float u = (time - begin) / (end - begin);
                return {seconds, dt, start + (finish - start) * u * u * (3.0f - 2.0f * u),
                        (finish - start) * 6.0f * u * (1.0f - u) / (end - begin)};
            };
            if (time < 0.50f) return rebound(immersion, 0.50f, bottom, 0.115f);
            if (time < 0.80f) return rebound(0.50f, 0.80f, 0.115f, -0.055f);
            if (time < 1.02f) return rebound(0.80f, 1.02f, -0.055f, 0.068f);
            if (time < 1.25f) return rebound(1.02f, 1.25f, 0.068f, -0.020f);
            if (time < 5.25f)
            {
                constexpr float omega = 2.0f * std::numbers::pi_v<float>;
                const float angle = omega * (time - 1.25f);
                return {seconds, dt, rest - 0.035f * std::cos(angle), 0.035f * omega * std::sin(angle)};
            }
            if (time < apex_time) return rebound(5.25f, apex_time, -0.020f, peak);
            const float u = (time - apex_time) / fall_duration;
            return {seconds, dt, peak - (peak - rest) * u * u, -impact_speed * u};
        }
    }

    WaterFrame WaterTankSimulation::PlanFrame(float delta_seconds, uint32_t freeze_frame) const
    {
        constexpr double max_dt = 1.0 / 120.0;
        double dt = std::isfinite(delta_seconds) ? std::clamp(0.5 * delta_seconds, 0.0, max_dt) : 0.0;
        if (freeze_frame)
        {
            const double remaining = freeze_frame / 60.0 - time_seconds_;
            dt = remaining > 1e-10 ? std::min(max_dt, remaining * 0.5) : 0.0;
        }

        WaterFrame frame;
        double t = time_seconds_;
        for (auto &step : frame.steps)
        {
            t += dt;
            if (t >= kPeriod - 1e-10) t = std::max(0.0, t - kPeriod);
            step = SampleBody(t, static_cast<float>(dt));
        }
        return frame;
    }
}
