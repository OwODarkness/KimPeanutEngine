#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include <gtest/gtest.h>

#include "editor_ui/ui_recording_backend.h"
#include "module/animation/editor/viewer_ui.h"
#include "module/animation/viewer_state.h"

namespace kpengine::animation
{
    namespace
    {
        using namespace editor::ui;

        class AnimationViewerUI : public testing::Test
        {
        protected:
            void SetUp() override
            {
                ASSERT_TRUE(recorder.Initialize({.logical_extent = extent}));
            }

            void LoadRig()
            {
                auto rig = std::make_shared<Model>();
                rig->nodes = {{.name = "Scene"}, {.name = "Arm", .parent = 0},
                              {.name = "Hand", .parent = 1}};
                rig->nodes[2].local_bind[1][3] = .5F;
                rig->bones = {{.node = 1}, {.node = 2}};
                rig->clips = {{"Idle", 2}, {"Wave", 3}};
                rig->bounds = {{-1, -1, -1}, {1, 1, 1}};
                state.Publish(std::move(rig));
            }

            void Input(std::string_view id, UiValue value, UiActionKind action)
            {
                recorder.QueueInput(context.SessionId(), context.FrameId() + 1, StableUiNodeId(id),
                                    std::move(value), action);
            }

            void Draw()
            {
                state.Update(0);
                context.BeginFrame(context.FrameId() + 1, {.observe = true, .viewport = {.logical_extent = extent}});
                view.Draw(context, state, state.model ? 101 : 0);
                EXPECT_TRUE(context.EndFrame().complete);
            }

            const UiOperation *Find(std::string_view id) const
            {
                for (const auto &operation : recorder.Operations())
                    if (operation.control.id == StableUiNodeId(id)) return &operation;
                return nullptr;
            }

            UiRecordingBackend recorder;
            UiContext context{1, recorder};
            UiVec2 extent{1280, 800};
            ViewerState state;
            ViewerUI view;
        };
    }

    TEST_F(AnimationViewerUI, TransportSelectsSeeksStopsAndRestoresReferencePose)
    {
        LoadRig();
        Input("animation.clip", std::int64_t{1}, UiActionKind::Select);
        Input("animation.speed", 0.5, UiActionKind::Select);
        Input("animation.loop", false, UiActionKind::Toggle);
        Input("animation.seconds", 2.5, UiActionKind::Edit);
        Draw();
        EXPECT_EQ(1, state.clip);
        EXPECT_FLOAT_EQ(.5F, state.speed);
        EXPECT_FLOAT_EQ(2.5F, state.time);
        EXPECT_FALSE(state.loop);
        EXPECT_FALSE(state.playing);
        ASSERT_NE(nullptr, Find("animation.ruler"));
        ASSERT_TRUE(Find("animation.ruler")->control.maximum.has_value());
        EXPECT_EQ(3.0, std::get<double>(*Find("animation.ruler")->control.maximum));

        Input("animation.toggle", false, UiActionKind::Activate);
        Draw();
        EXPECT_TRUE(state.playing);
        Input("animation.stop", false, UiActionKind::Activate);
        Draw();
        EXPECT_FALSE(state.playing);
        EXPECT_FLOAT_EQ(0, state.time);
        Input("animation.clip", std::int64_t{-1}, UiActionKind::Select);
        Draw();
        EXPECT_EQ(-1, state.clip);
        EXPECT_EQ(nullptr, Find("animation.ruler"));
        ASSERT_NE(nullptr, Find("animation.toggle"));
        EXPECT_FALSE(Find("animation.toggle")->control.enabled);
    }

    TEST_F(AnimationViewerUI, SelectionSurvivesFilteringAndReplacementClearsWeightView)
    {
        LoadRig();
        Input("animation.filter", std::string{"HAND"}, UiActionKind::Edit);
        Input("animation.node.2", true, UiActionKind::Select);
        Input("animation.weights", true, UiActionKind::Toggle);
        Draw();
        EXPECT_EQ(nullptr, Find("animation.node.1"));
        EXPECT_EQ(2, state.selected_node);
        EXPECT_EQ(1, state.weight_bone);
        EXPECT_NE(nullptr, Find("animation.weight.legend"));
        const auto *canvas = Find("animation.canvas");
        ASSERT_NE(nullptr, canvas);
        ASSERT_FALSE(canvas->canvas_primitives.empty());
        EXPECT_EQ(101, canvas->canvas_primitives.front().image);
        const auto circles = [](const UiCanvasPrimitive &p) { return p.kind == UiCanvasPrimitiveKind::Circle; };
        EXPECT_TRUE(std::any_of(canvas->canvas_primitives.begin(), canvas->canvas_primitives.end(), circles));

        Input("animation.filter", std::string{}, UiActionKind::Edit);
        Input("animation.bones", false, UiActionKind::Toggle);
        Draw();
        EXPECT_EQ(2, state.selected_node);
        canvas = Find("animation.canvas");
        ASSERT_NE(nullptr, canvas);
        EXPECT_TRUE(std::none_of(canvas->canvas_primitives.begin(), canvas->canvas_primitives.end(), circles));
        LoadRig();
        Draw();
        EXPECT_EQ(1, state.selected_node);
        EXPECT_EQ(-1, state.weight_bone);
        EXPECT_EQ(nullptr, Find("animation.weight.legend"));
    }

    TEST_F(AnimationViewerUI, NarrowViewportSwitchesBetweenCanvasAndTreeDuringRecovery)
    {
        extent = {460, 620};
        state.error = "Missing rig";
        Draw();
        EXPECT_NE(nullptr, Find("animation.browse"));
        EXPECT_EQ(nullptr, Find("animation.clip"));
        EXPECT_EQ(nullptr, Find("animation.tree"));
        EXPECT_NE(nullptr, Find("animation.canvas"));
        EXPECT_FLOAT_EQ(extent.x, state.preview_width);

        LoadRig();
        Input("animation.sidebar", false, UiActionKind::Activate);
        Draw();
        Draw();
        EXPECT_NE(nullptr, Find("animation.node.2"));
        EXPECT_EQ(nullptr, Find("animation.canvas"));
        EXPECT_NE(nullptr, Find("animation.ruler"));

        extent = {850, 710};
        Draw();
        EXPECT_NE(nullptr, Find("animation.tabs"));
        EXPECT_NE(nullptr, Find("animation.canvas"));
        EXPECT_LT(state.preview_width, extent.x);
        EXPECT_GT(state.preview_height, 0);
    }
}
