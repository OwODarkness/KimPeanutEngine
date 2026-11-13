#include "editor/profile/editor_metric.h"
#include "editor/profile/editor_profile_bar.h"
#include "editor/ui/api/editor_ui/ui_recording_backend.h"
#include "editor/ui/api/editor_ui/ui_session.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace kpengine::editor
{
    TEST(EditorProfileBarTest, RendersMetricAndHistoryThroughNeutralUi)
    {
        auto backend = std::make_unique<ui::UiRecordingBackend>();
        auto *const recording = backend.get();
        ui::UiSession session(std::move(backend));
        ASSERT_TRUE(session.Initialize({{640.0F, 480.0F}, {1.0F, 1.0F}, {0.0F, 0.0F}}));

        int sample = 0;
        std::vector<std::unique_ptr<EditorMetric>> metrics;
        metrics.push_back(std::make_unique<EditorFuncMetric>("FPS",
            [] { return std::string{"60"}; },
            [&sample] { return static_cast<float>(++sample); }, 8));
        EditorProfileBarComponent bar(std::move(metrics));
        bar.ApplyLayout(EditorRect{0.0F, 444.0F, 640.0F, 36.0F});

        ui::UiFrameResult frame;
        for (std::uint64_t index = 1; index <= 2; ++index)
        {
            ASSERT_TRUE(session.BeginFrame({.frame = index, .observe = true,
                .viewport = {{640.0F, 480.0F}, {1.0F, 1.0F}, {0.0F, 0.0F}}}));
            bar.RenderWithContext(session.Context());
            frame = session.EndFrame();
            ASSERT_TRUE(frame.complete);
        }

        EXPECT_EQ(sample, 2);
        const auto chart = std::find_if(frame.observations.begin(), frame.observations.end(),
            [](const ui::UiNodeObservation &node)
            { return node.role == ui::UiRole::Chart && node.chart.has_value(); });
        ASSERT_NE(chart, frame.observations.end());
        EXPECT_EQ(chart->label, "Metric history");
        EXPECT_FALSE(chart->chart->draw_axes);
        EXPECT_FALSE(chart->chart->draw_grid);
        ASSERT_EQ(chart->chart->series.size(), 1U);
        ASSERT_EQ(chart->chart->series.front().points.size(), 2U);
        EXPECT_DOUBLE_EQ(chart->chart->series.front().points.back().y, 2.0);
        EXPECT_FALSE(recording->Operations().empty());
    }
}
