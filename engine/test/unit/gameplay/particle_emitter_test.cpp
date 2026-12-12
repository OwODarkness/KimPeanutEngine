#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

#include <gtest/gtest.h>

#include "gameplay/component/particle_emitter_component.h"
#include "gameplay/gameplay_clock.h"
#include "gameplay/world/gameplay_world.h"

namespace kpengine::gameplay
{
    namespace
    {
        constexpr float kStep = 1.f / kFixedTickRate;

        struct ParticleSink final : render::IParticleSourceSink
        {
            render::ParticleSourceHandle EnqueueCreate() override { return {0, generation}; }

            bool EnqueueUpdate(render::ParticleSourceHandle handle,
                               std::shared_ptr<const render::ParticlePacket> packet) override
            {
                EXPECT_EQ(handle.generation, generation);
                if (throw_on_update)
                    throw std::runtime_error("injected particle publication failure");
                latest = std::move(packet);
                return true;
            }

            bool EnqueueDestroy(render::ParticleSourceHandle handle) override
            {
                EXPECT_EQ(handle.generation, generation);
                ++generation;
                latest.reset();
                return true;
            }

            uint16_t generation = 0;
            bool throw_on_update = false;
            std::shared_ptr<const render::ParticlePacket> latest;
        };

        uint64_t SampleHash(const render::ParticlePacket &packet)
        {
            uint64_t hash = 14695981039346656037ULL;
            for (const auto &sample : packet.samples)
                for (const float field : {sample.center.x_, sample.center.y_, sample.center.z_,
                                          sample.half_size, sample.linear_rgb.x_, sample.linear_rgb.y_,
                                          sample.linear_rgb.z_, sample.opacity})
                    hash = (hash ^ std::bit_cast<uint32_t>(field)) * 1099511628211ULL;
            return hash;
        }
    }

    TEST(ParticleSimulationTest, ExpiresBeforeBirthAndDrainsAfterStop)
    {
        ParticleSimulation sim({});
        EXPECT_TRUE(sim.GetParticles().empty());
        for (uint32_t tick = 1; tick <= 241; ++tick)
        {
            sim.Step({});
            EXPECT_EQ(sim.GetParticles().size(), tick == 241 ? 240u : tick + 16);
        }
        EXPECT_EQ(sim.GetDroppedCount(), 0u);
        EXPECT_EQ(sim.GetParticles().front().serial, 17u);
        sim.Restart();
        for (int i = 0; i < 120; ++i)
            sim.Step({});
        sim.Stop();
        for (int i = 0; i < 240; ++i)
            sim.Step({});
        EXPECT_TRUE(sim.GetParticles().empty());
    }

    TEST(ParticleSimulationTest, CarriesFractionalBirthsButDiscardsExcessRequests)
    {
        ParticleEmitterActorDesc desc;
        desc.rate_per_second = 7;
        desc.burst = 0;
        ParticleSimulation slow(desc);
        for (int i = 0; i < 120; ++i)
            slow.Step({});
        EXPECT_EQ(slow.GetParticles().size(), 7u);

        desc.rate_per_second = 120;
        desc.capacity = desc.burst = 8;
        desc.lifetime_seconds = 0.001f;
        ParticleSimulation full(desc);
        full.Step({});
        EXPECT_EQ(full.GetDroppedCount(), 1u);
        full.Step({});
        ASSERT_EQ(full.GetParticles().size(), 1u);
        EXPECT_EQ(full.GetParticles().front().serial, 9u);
        full.Restart();
        EXPECT_EQ(full.GetDroppedCount(), 0u);
    }

    TEST(ParticleSimulationTest, PinsSeededVelocityAndIsIndependentOfOtherEmitters)
    {
        ParticleEmitterActorDesc desc;
        desc.velocity = {};
        desc.velocity_spread = {1.f, 1.f, 1.f};
        ParticleSimulation first(desc), replay(desc);
        ++desc.seed;
        ParticleSimulation other(desc);
        first.Step({});
        other.Step({});
        replay.Step({});
        const auto velocity = first.GetParticles().front().velocity;
        EXPECT_FLOAT_EQ(velocity.x_, -0.1216083765f);
        EXPECT_FLOAT_EQ(velocity.y_, 0.5778045654f);
        EXPECT_FLOAT_EQ(velocity.z_, 0.3153697252f);
        EXPECT_EQ(velocity, replay.GetParticles().front().velocity);
        EXPECT_NE(velocity, other.GetParticles().front().velocity);
    }

    TEST(ParticleSimulationTest, IntegratesWorldGravityAndIgnoresScaleAndLaterMotion)
    {
        ParticleEmitterActorDesc desc;
        desc.velocity_spread = {};
        desc.velocity = {1.f, 2.f, 3.f};
        desc.gravity = {-2.f, -4.f, 0.2f};
        Transform3f pose{{4.f, 1.f, 6.f}, {0.f, 90.f, 0.f}, {2.f, 4.f, 6.f}};
        ParticleSimulation sim(desc);
        sim.Step(pose);
        const auto velocity = pose.rotator_.RotateVector(desc.velocity);
        constexpr int n = 120;
        for (int i = 0; i < n; ++i)
            sim.Step({});
        const auto expected = pose.position_ + velocity * (n * kStep) +
                              desc.gravity * (n * (n + 1) * 0.5f * kStep * kStep);
        for (size_t axis = 0; axis < 3; ++axis)
            EXPECT_NEAR(expected[axis], sim.GetParticles().front().position[axis], 0.0001f);
        EXPECT_EQ(sim.GetParticles().back().position, Vector3f{});
    }

    TEST(ParticleEmitterTest, HoldsAndReplaysWithoutChangingEarlierSnapshots)
    {
        ParticleSink sink;
        GameplayWorld world(nullptr, nullptr, nullptr, &sink);
        const auto handle = CreateParticleEmitterActor(world, {});
        ASSERT_TRUE(handle.IsValid());
        auto *emitter = world.FindActor(handle)->FindComponent<ParticleEmitterComponent>();
        ASSERT_NE(emitter, nullptr);
        ASSERT_TRUE(emitter->RestartAndHold(120));
        ASSERT_TRUE(sink.latest);
        EXPECT_TRUE(sink.latest->samples.empty());
        for (int i = 0; i < 120; ++i)
            world.Tick(kStep);
        const auto held = sink.latest;
        ASSERT_EQ(held->samples.size(), 136u);
        EXPECT_EQ(held->tick, 120u);
        EXPECT_NEAR(held->samples.front().opacity, 1.f - 119.f / 240.f, 1e-6f);
        const auto hash = SampleHash(*held);
        world.Tick(kStep);
        EXPECT_EQ(held, sink.latest);
        EXPECT_FALSE(emitter->RestartAndHold(ParticleEmitterComponent::kMaxHoldTick + 1));
        EXPECT_TRUE(emitter->IsHeld());
        ASSERT_TRUE(emitter->RestartAndHold(120));
        for (int i = 0; i < 120; ++i)
            world.Tick(kStep);
        EXPECT_EQ(SampleHash(*sink.latest), hash);
        EXPECT_EQ(sink.latest->sequence, held->sequence + 1);
        emitter->Stop();
        for (int i = 0; i < 240; ++i)
            world.Tick(kStep);
        EXPECT_TRUE(sink.latest->samples.empty());
        ASSERT_TRUE(world.DeactivateActor(handle));
        EXPECT_FALSE(sink.latest);
        ASSERT_TRUE(world.ActivateActor(handle));
        EXPECT_TRUE(emitter->RestartAndHold(0));
        world.Tick(kStep);
        EXPECT_EQ(sink.latest->tick, 0u);
        ASSERT_TRUE(world.DestroyActor(handle));
        EXPECT_EQ(sink.generation, 2u);
        EXPECT_EQ(SampleHash(*held), hash);
    }

    TEST(ParticleEmitterTest, CandleBoundsEncloseFlickerAndClearWhenBurstDies)
    {
        ParticleSink sink;
        GameplayWorld world(nullptr, nullptr, nullptr, &sink);
        ParticleEmitterActorDesc desc;
        desc.candle_flame = true;
        desc.rate_per_second = 0;
        desc.burst = 1;
        desc.velocity = desc.velocity_spread = desc.gravity = {};
        desc.lifetime_seconds = kStep * 2;
        ASSERT_TRUE(CreateParticleEmitterActor(world, desc).IsValid());
        world.Tick(kStep);
        world.Tick(kStep);
        ASSERT_TRUE(sink.latest->candle_flame);
        ASSERT_EQ(sink.latest->samples.size(), 1u);
        const auto &sample = sink.latest->samples.front();
        EXPECT_NE(sample.center, Vector3f{});
        const float radius = desc.half_size * std::numbers::sqrt2_v<float>;
        EXPECT_EQ(sink.latest->world_bounds.min_, sample.center - radius);
        EXPECT_EQ(sink.latest->world_bounds.max_, sample.center + radius);
        world.Tick(kStep);
        EXPECT_TRUE(sink.latest->samples.empty());
    }

    TEST(ParticleEmitterTest, CandleSeedsVaryTheMotionAndReplayAtTheWick)
    {
        ParticleSink sink;
        GameplayWorld world(nullptr, nullptr, nullptr, &sink);
        ParticleEmitterActorDesc desc;
        desc.candle_flame = true;
        desc.burst = 0;
        desc.velocity_spread = {};
        desc.lifetime_seconds = 0.25f;
        const auto sample = [&](uint32_t seed) {
            desc.seed = seed;
            auto handle = CreateParticleEmitterActor(world, desc);
            for (int i = 0; i < 60; ++i) world.Tick(kStep);
            auto packet = sink.latest;
            EXPECT_TRUE(world.DestroyActor(handle));
            return packet;
        };
        auto a = sample(17);
        auto b = sample(18);
        ASSERT_EQ(a->samples.size(), 30u);
        ASSERT_EQ(b->samples.size(), 30u);
        EXPECT_EQ(a->samples.back().center, Vector3f{});
        EXPECT_NE(a->samples.front().center, b->samples.front().center);
        EXPECT_NE(a->samples.front().half_size, b->samples.front().half_size);
        EXPECT_NE(a->samples.front().linear_rgb, b->samples.front().linear_rgb);
        EXPECT_EQ(SampleHash(*a), SampleHash(*sample(17)));
    }

    TEST(ParticleEmitterTest, CalmCandleLimitsBrightnessAndWidthChangesAtFixedRate)
    {
        ParticleSink sink;
        GameplayWorld world(nullptr, nullptr, nullptr, &sink);
        ParticleEmitterActorDesc desc;
        desc.candle_flame = true;
        desc.burst = 0;
        desc.lifetime_seconds = 0.25f;
        for (uint32_t seed : {1u, 17u, 925u, 1000u})
        {
            desc.seed = seed;
            const auto handle = CreateParticleEmitterActor(world, desc);
            ASSERT_TRUE(handle.IsValid());
            world.Tick(kStep);
            const auto first = sink.latest->samples.back();
            float variation = 0.f;
            for (int i = 0; i < 4 * kFixedTickRate; ++i)
            {
                const auto before = sink.latest->samples.back();
                world.Tick(kStep);
                const auto &after = sink.latest->samples.back();
                EXPECT_NEAR(before.linear_rgb.x_, after.linear_rgb.x_, 0.6f * desc.linear_rgb.x_ * kStep);
                EXPECT_NEAR(before.half_size, after.half_size, 0.85f * desc.half_size * kStep);
                variation = std::max(variation, std::abs(first.linear_rgb.x_ - after.linear_rgb.x_));
            }
            EXPECT_GT(variation, 0.03f * desc.linear_rgb.x_);
            ASSERT_TRUE(world.DestroyActor(handle));
        }
    }

    TEST(ParticleSimulationTest, BoundsSingleEmitterColorAtFullOverlap)
    {
        ParticleEmitterActorDesc desc;
        desc.capacity = 32;
        desc.linear_rgb = {0.f, 2047.f, 0.f};
        EXPECT_TRUE(IsValidParticleEmitter(desc));
        desc.linear_rgb.y_ = 2048.f;
        EXPECT_FALSE(IsValidParticleEmitter(desc));
        desc.candle_flame = true;
        desc.linear_rgb = {0.f, 0.f, 136.f};
        EXPECT_TRUE(IsValidParticleEmitter(desc));
        desc.linear_rgb.z_ = 137.f;
        EXPECT_FALSE(IsValidParticleEmitter(desc));
        desc.linear_rgb = {std::numeric_limits<float>::max(), 0.f, 0.f};
        EXPECT_FALSE(IsValidParticleEmitter(desc));
    }

    TEST(ParticleSimulationTest, WrapsExtremeSpawnRotationWithoutLosingVelocity)
    {
        ParticleEmitterActorDesc desc;
        desc.velocity_spread = {};
        desc.velocity = {1.f, 2.f, 3.f};
        ParticleSimulation sim(desc);
        Transform3f pose{};
        pose.rotator_ = {2e38f, -2e38f, 3e38f};
        sim.Step(pose);
        ASSERT_FALSE(sim.GetParticles().empty());
        const Rotatorf wrapped{std::fmod(2e38f, 360.f), std::fmod(-2e38f, 360.f),
                               std::fmod(3e38f, 360.f)};
        EXPECT_EQ(sim.GetParticles().front().velocity, wrapped.RotateVector(desc.velocity));
    }

    TEST(ParticleEmitterTest, FailedInitialPublicationReleasesActorAndSource)
    {
        ParticleSink sink;
        GameplayWorld world(nullptr, nullptr, nullptr, &sink);
        sink.throw_on_update = true;
        EXPECT_THROW(CreateParticleEmitterActor(world, {}), std::runtime_error);
        EXPECT_EQ(world.ListActors(0, 1).total_count, 0u);
        EXPECT_EQ(sink.generation, 1u);
        EXPECT_FALSE(sink.latest);
        world.ReclaimDestroyedActors();
        sink.throw_on_update = false;
        ASSERT_TRUE(CreateParticleEmitterActor(world, {}).IsValid());
        EXPECT_TRUE(sink.latest);
    }

    TEST(ParticleEmitterTest, SupportsHeadlessWorldAndRejectsInvalidInputs)
    {
        GameplayWorld world;
        ParticleEmitterActorDesc desc;
        const auto handle = CreateParticleEmitterActor(world, desc);
        ASSERT_TRUE(handle.IsValid());
        world.Tick(kStep);
        auto *emitter = world.FindActor(handle)->FindComponent<ParticleEmitterComponent>();
        ASSERT_NE(emitter, nullptr);
        EXPECT_EQ(emitter->GetLiveCount(), 17u);
        desc.capacity = 4097;
        EXPECT_FALSE(CreateParticleEmitterActor(world, desc).IsValid());
        desc.capacity = 256;
        desc.lifetime_seconds = std::numeric_limits<float>::max();
        EXPECT_FALSE(CreateParticleEmitterActor(world, desc).IsValid());
        desc.lifetime_seconds = 2.f;
        desc.velocity.y_ = desc.velocity_spread.y_ = 3e38f;
        EXPECT_FALSE(IsValidParticleEmitter(desc));
        desc = {};
        desc.half_size = 3e38f;
        EXPECT_FALSE(IsValidParticleEmitter(desc));
    }
}
