#include <gtest/gtest.h>

#include "render/particle_source_registry.h"

namespace kpengine::render
{
    TEST(ParticleSourceRegistryTest, CoalescesUpdatesWithoutInvalidatingHeldFrames)
    {
        ParticleSourceRegistry registry;
        const auto handle = registry.EnqueueCreate();
        auto first = std::make_shared<ParticlePacket>();
        first->samples.resize(1);
        ASSERT_TRUE(registry.EnqueueUpdate(handle, std::move(first)));
        const auto frame = registry.Snapshot();
        ASSERT_EQ(frame.size(), 1u);
        std::weak_ptr<const ParticlePacket> previous;
        for (uint64_t tick = 1; tick <= 1000; ++tick)
        {
            auto next = std::make_shared<ParticlePacket>();
            next->tick = tick;
            const auto current = std::weak_ptr<const ParticlePacket>{next};
            ASSERT_TRUE(registry.EnqueueUpdate(handle, std::move(next)));
            ASSERT_TRUE(previous.expired());
            previous = current;
        }
        const auto empty = registry.Snapshot();
        ASSERT_EQ(empty.size(), 1u);
        EXPECT_EQ(empty[0]->tick, 1000);
        EXPECT_TRUE(empty[0]->samples.empty());
        EXPECT_EQ(registry.Snapshot()[0], empty[0]);
        EXPECT_TRUE(registry.EnqueueDestroy(handle));
        EXPECT_TRUE(registry.Snapshot().empty());
        EXPECT_EQ(frame[0]->samples.size(), 1u);
    }

    TEST(ParticleSourceRegistryTest, ReusesHighSlotAfterOutOfOrderUnload)
    {
        ParticleSourceRegistry registry;
        const auto low = registry.EnqueueCreate();
        const auto high = registry.EnqueueCreate();
        ASSERT_TRUE(registry.EnqueueDestroy(low));
        ASSERT_TRUE(registry.EnqueueDestroy(high));
        EXPECT_TRUE(registry.Snapshot().empty());
        const auto current = registry.EnqueueCreate();
        ASSERT_EQ(current.id, high.id);
        EXPECT_TRUE(registry.EnqueueUpdate(current, std::make_shared<ParticlePacket>()));
        EXPECT_EQ(registry.Snapshot().size(), 1u);
        EXPECT_FALSE(registry.EnqueueDestroy(high));
    }

    TEST(ParticleSourceRegistryTest, RejectsStaleHandlesAfterReuseAndClear)
    {
        ParticleSourceRegistry registry;
        const auto old = registry.EnqueueCreate();
        ASSERT_TRUE(registry.EnqueueDestroy(old));
        const auto current = registry.EnqueueCreate();
        EXPECT_NE(old, current);
        EXPECT_FALSE(registry.EnqueueUpdate(old, std::make_shared<ParticlePacket>()));
        EXPECT_FALSE(registry.EnqueueDestroy(old));
        EXPECT_FALSE(registry.EnqueueUpdate(current, {}));
        ASSERT_TRUE(registry.EnqueueUpdate(current, std::make_shared<ParticlePacket>()));
        registry.Clear();
        EXPECT_TRUE(registry.Snapshot().empty());
        EXPECT_NE(registry.EnqueueCreate(), current);
        EXPECT_FALSE(registry.EnqueueDestroy(current));
    }
}
