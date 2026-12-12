#pragma once

#include <array>
#include <cstdint>

namespace kpengine::physics
{
    struct WaterStep
    {
        double time_seconds = 0.0;
        float dt = 0.0f;
        float body_y = 0.0f;
        float body_velocity_y = 0.0f;
    };

    struct WaterFrame
    {
        std::array<WaterStep, 2> steps;
    };

    // State per grid cell is surface elevation, X/Z discharge and transported foam.
    class WaterTankSimulation final
    {
    public:
        static constexpr uint32_t kGrid = 192;
        static constexpr float kRestDepth = 0.8f;
        static constexpr float kGravity = 0.22f;
        static constexpr float kMaxSpeed = 0.13f;
        static constexpr float kMaxElevation = 0.24f;
        static constexpr double kPeriod = 6.0;

        // A positive freeze frame requests a reproducible 60 Hz replay.
        WaterFrame PlanFrame(float delta_seconds, uint32_t freeze_frame = 0) const;
        void Commit(const WaterFrame &frame) noexcept { time_seconds_ = frame.steps.back().time_seconds; }
        double TimeSeconds() const noexcept { return time_seconds_; }

    private:
        double time_seconds_ = 0.0;
    };
}
