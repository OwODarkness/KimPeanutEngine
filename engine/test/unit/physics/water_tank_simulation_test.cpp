#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>

#include "physics/water_tank_simulation.h"

namespace
{
    using kpengine::physics::WaterFrame;
    using kpengine::physics::WaterStep;
    using kpengine::physics::WaterTankSimulation;

    constexpr float kMaxStep = 1.0f / 120.0f;

    void ExpectHeldPose(const WaterFrame &frame, const WaterStep &pose)
    {
        for (const auto &step : frame.steps)
        {
            EXPECT_FLOAT_EQ(step.dt, 0.0f);
            EXPECT_DOUBLE_EQ(step.time_seconds, pose.time_seconds);
            EXPECT_FLOAT_EQ(step.body_y, pose.body_y);
            EXPECT_FLOAT_EQ(step.body_velocity_y, pose.body_velocity_y);
        }
    }

    TEST(WaterTankSimulationTest, AdvancesOnlyOnCommit)
    {
        WaterTankSimulation sim;
        constexpr float delta = 1.0f / 128.0f;
        const auto first = sim.PlanFrame(delta);
        EXPECT_DOUBLE_EQ(sim.TimeSeconds(), 0.0);
        EXPECT_DOUBLE_EQ(first.steps[0].time_seconds, delta * 0.5);
        EXPECT_DOUBLE_EQ(first.steps[1].time_seconds, delta);
        for (const auto &step : first.steps)
            EXPECT_FLOAT_EQ(step.dt, delta * 0.5f);

        const auto retry = sim.PlanFrame(delta);
        EXPECT_DOUBLE_EQ(retry.steps[1].time_seconds, first.steps[1].time_seconds);
        EXPECT_FLOAT_EQ(retry.steps[1].body_y, first.steps[1].body_y);
        sim.Commit(retry);
        EXPECT_DOUBLE_EQ(sim.TimeSeconds(), delta);
        EXPECT_DOUBLE_EQ(sim.PlanFrame(delta).steps[0].time_seconds, delta * 1.5);
    }

    TEST(WaterTankSimulationTest, InvalidDeltasHoldTheCommittedPose)
    {
        WaterTankSimulation sim;
        const auto first = sim.PlanFrame(0.01f);
        sim.Commit(first);
        const auto &pose = first.steps.back();
        constexpr float infinity = std::numeric_limits<float>::infinity();
        for (float delta : {0.0f, -0.25f, infinity, -infinity, std::numeric_limits<float>::quiet_NaN()})
        {
            const auto hold = sim.PlanFrame(delta);
            ExpectHeldPose(hold, pose);
            sim.Commit(hold);
            EXPECT_DOUBLE_EQ(sim.TimeSeconds(), pose.time_seconds);
        }
    }

    TEST(WaterTankSimulationTest, CapsSlowFramesWithinTheTwoDimensionalCflLimit)
    {
        const WaterTankSimulation sim;
        constexpr float cell_width = 2.0f / WaterTankSimulation::kGrid;
        constexpr float max_depth = WaterTankSimulation::kRestDepth + WaterTankSimulation::kMaxElevation;
        const float signal_speed = WaterTankSimulation::kMaxSpeed + std::sqrt(WaterTankSimulation::kGravity * max_depth);
        const auto slow = sim.PlanFrame(1.0f);
        for (const auto &step : slow.steps)
        {
            EXPECT_FLOAT_EQ(step.dt, kMaxStep);
            EXPECT_LE(2.0f * signal_speed * step.dt / cell_width, 0.98f);
        }
        EXPECT_NEAR(slow.steps.back().time_seconds, 1.0 / 60.0, 1e-9);
    }

    TEST(WaterTankSimulationTest, FallingBodyCrossesTheCycleBoundaryContinuously)
    {
        WaterTankSimulation sim;
        const auto initial = sim.PlanFrame(0.0f).steps[0];
        constexpr float frame_dt = 1.0f / 60.0f;
        for (int frame = 0; frame < 359; ++frame)
            sim.Commit(sim.PlanFrame(frame_dt));

        const auto wrap = sim.PlanFrame(frame_dt);
        const auto &before = wrap.steps[0];
        const auto &impact = wrap.steps[1];
        EXPECT_NEAR(before.time_seconds, WaterTankSimulation::kPeriod - 1.0 / 120.0, 1e-8);
        EXPECT_NEAR(impact.time_seconds, 0.0, 1e-8);
        EXPECT_NEAR(impact.body_y, initial.body_y, 1e-5f);
        EXPECT_NEAR(impact.body_velocity_y, initial.body_velocity_y, 1e-5f);
        EXPECT_LT(impact.body_velocity_y, 0.0f);

        sim.Commit(wrap);
        const auto after = sim.PlanFrame(frame_dt).steps[0];
        EXPECT_NEAR(after.time_seconds, 1.0 / 120.0, 1e-8);
        EXPECT_GT(before.body_y, impact.body_y);
        EXPECT_GT(impact.body_y, after.body_y);
        EXPECT_NEAR((after.body_y - before.body_y) / (2.0f * kMaxStep), impact.body_velocity_y, 0.05f);
    }

    TEST(WaterTankSimulationTest, ReplayCountsCommittedFramesThenHoldsTheRequestedPose)
    {
        WaterTankSimulation sim;
        constexpr uint32_t freeze_frame = 359;
        for (uint32_t frame = 1; frame <= freeze_frame; ++frame)
        {
            const auto discarded = sim.PlanFrame(0.0f, freeze_frame);
            const auto plan = sim.PlanFrame(frame % 2 == 0 ? 0.001f : 0.5f, freeze_frame);
            EXPECT_DOUBLE_EQ(discarded.steps.back().time_seconds, plan.steps.back().time_seconds);
            for (const auto &step : plan.steps)
                EXPECT_FLOAT_EQ(step.dt, kMaxStep);
            sim.Commit(plan);
            EXPECT_NEAR(sim.TimeSeconds(), frame / 60.0, 1e-9);
        }

        const auto pose = sim.PlanFrame(0.0f).steps[0];
        for (float delta : {0.0f, 0.001f, 0.5f})
        {
            const auto hold = sim.PlanFrame(delta, freeze_frame);
            ExpectHeldPose(hold, pose);
            sim.Commit(hold);
        }
    }
}
