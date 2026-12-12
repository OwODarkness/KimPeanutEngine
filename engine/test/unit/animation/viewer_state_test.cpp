#include <chrono>
#include <thread>

#include <gtest/gtest.h>

#include "module/animation/viewer_state.h"

namespace kpengine::animation
{
    TEST(AnimationViewer, PlaybackIsIndependentAndRetainsOvershoot)
    {
        auto model = std::make_shared<Model>();
        model->clips.push_back({"Walk", 2});
        model->nodes.emplace_back();
        model->bounds = {{-1, -1, -1}, {1, 1, 1}};
        ViewerState a, b;
        a.Publish(model);
        b.Publish(model);
        a.speed = 2;
        a.Update(1.25f);
        EXPECT_FLOAT_EQ(a.time, 0.5f);
        EXPECT_FLOAT_EQ(b.time, 0);
        EXPECT_NEAR(a.projected_nodes[0].x_, 0.5f, 0.0001f);
        a.loop = false;
        a.Update(1);
        EXPECT_FALSE(a.playing);
        EXPECT_FLOAT_EQ(a.time, 2);
        a.SelectClip(-1);
        a.Update(1);
        EXPECT_FALSE(a.playing);
        EXPECT_FLOAT_EQ(a.time, 0);
    }

    TEST(AnimationViewer, FailedReimportKeepsCurrentRig)
    {
        ViewerState state;
        const auto load = [&](std::string path) {
            state.Open(std::move(path));
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while (state.loading && std::chrono::steady_clock::now() < deadline)
            {
                if (auto next = state.PollImport())
                    state.Publish(std::move(next));
                else
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        load(KP_ANIMATION_FIXTURE);
        ASSERT_TRUE(state.model) << state.error;
        const auto first = state.model;
        state.Update(0.1f);
        const float time = state.time;
        load("missing-model.glb");
        EXPECT_FALSE(state.loading);
        EXPECT_FALSE(state.error.empty());
        EXPECT_EQ(first, state.model);
        EXPECT_EQ(KP_ANIMATION_FIXTURE, state.path);
        EXPECT_EQ(state.time, time);
    }
}
