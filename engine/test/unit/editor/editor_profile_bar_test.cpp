#include "editor/profile/editor_metric.h"
#include "editor/profile/editor_profile_bar.h"
#include "editor/ui/api/editor_ui/ui_recording_backend.h"
#include "editor/ui/api/editor_ui/ui_session.h"
#include "editor/ui/api/editor_ui/ui_imgui_backend.h"
#include <imgui.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace kpengine::editor
{
    TEST(EditorProfileBarTest, NativeLabelPositionsDoNotMoveWhenValuesGrow)
    {
        struct NativeContext
        {
            ImGuiContext *value = ImGui::CreateContext();
            ~NativeContext() { ImGui::DestroyContext(value); }
        } native;
        auto &io = ImGui::GetIO();
        io.IniFilename = nullptr; io.DisplaySize = {1280, 480}; io.DeltaTime = 1.0F / 60.0F;
        io.Fonts->AddFontDefault(); ASSERT_TRUE(io.Fonts->Build());
        ui::UiSession session(ui::CreateImGuiInlineBackend());
        ASSERT_TRUE(session.Initialize({.logical_extent = {1280, 480}}));
        bool expanded = false;
        std::vector<std::unique_ptr<EditorMetric>> metrics;
        const std::vector<std::string> names{"FPS", "Frame", "CPU", "GPU", "API", "GPU use", "VRAM", "Mem"};
        for (const auto &name : names) metrics.push_back(std::make_unique<EditorFuncMetric>(name.c_str(), [&expanded] {
            return expanded ? std::string{"15360 MiB"} : std::string{"N/A"};
        }, name == "Frame" || name == "Mem" ? EditorFuncMetric::PlotSampler{[] { return 1.0F; }} : EditorFuncMetric::PlotSampler{},
            name == "Frame" || name == "Mem" ? 8 : 0));
        EditorProfileBarComponent bar(std::move(metrics));
        uint64_t sequence = 0;
        for (float width : {1920.0F, 1280.0F, 640.0F})
        {
            io.DisplaySize.x = width;
            bar.ApplyLayout(EditorRect{0, 436, width, 44});
            std::vector<ui::UiRect> previous;
            for (int frame = 0; frame < 3; ++frame)
            {
                expanded = frame == 2;
                ImGui::NewFrame();
                ASSERT_TRUE(session.BeginFrame({.frame = ++sequence, .observe = true,
                    .viewport = {.logical_extent = {width, 480}}}));
                bar.RenderWithContext(session.Context());
                const auto result = session.EndFrame(); ImGui::Render();
                ASSERT_TRUE(result.complete);
                std::vector<ui::UiRect> positions;
                for (const auto &name : names)
                {
                    const auto found = std::find_if(result.observations.begin(), result.observations.end(),
                        [&](const auto &node) { return node.role == ui::UiRole::Text && node.label == name; });
                    ASSERT_NE(found, result.observations.end());
                    EXPECT_LT(found->bounds.min.x, width) << name;
                    EXPECT_LE(found->bounds.max.y, 480) << name;
                    positions.push_back(found->bounds);
                }
                if (frame == 1) previous = positions;
                if (frame == 2) for (size_t i = 0; i < positions.size(); ++i)
                {
                    EXPECT_FLOAT_EQ(positions[i].min.x, previous[i].min.x) << names[i];
                    EXPECT_FLOAT_EQ(positions[i].min.y, previous[i].min.y) << names[i];
                }
                if (width == 1920 && frame > 0)
                {
                    std::vector<ui::UiRect> plots;
                    for (const auto &node : result.observations) if (node.role == ui::UiRole::Chart) plots.push_back(node.bounds);
                    ASSERT_EQ(plots.size(), 2);
                    EXPECT_LT(plots[0].min.x, positions[2].min.x);
                    EXPECT_LT(plots[0].max.x, plots[1].min.x);
                    EXPECT_LE(plots[1].max.x, width);
                }
            }
        }
    }

    TEST(EditorProfileBarTest, ReservesStableMetricColumnsAcrossChangingDigitsAndCompactLayout)
    {
        ui::UiSession session(std::make_unique<ui::UiRecordingBackend>());
        ASSERT_TRUE(session.Initialize({{640.0F, 480.0F}, {1.0F, 1.0F}, {0.0F, 0.0F}}));
        bool expanded = false;
        std::vector<std::unique_ptr<EditorMetric>> metrics;
        for (const char *name : {"FPS", "Frame", "CPU", "GPU", "API", "GPU use", "VRAM", "Mem"})
            metrics.push_back(std::make_unique<EditorFuncMetric>(name, [&expanded] {
                return expanded ? std::string{"15360 MiB"} : std::string{"N/A"};
            }));
        EditorProfileBarComponent bar(std::move(metrics));
        bar.ApplyLayout(EditorRect{0.0F, 436.0F, 640.0F, 44.0F});
        std::vector<std::size_t> previous;
        for (uint64_t frame = 1; frame <= 2; ++frame)
        {
            expanded = frame == 2;
            ASSERT_TRUE(session.BeginFrame({.frame = frame, .observe = true,
                .viewport = {{640.0F, 480.0F}, {1.0F, 1.0F}, {0.0F, 0.0F}}}));
            bar.RenderWithContext(session.Context());
            const auto result = session.EndFrame();
            ASSERT_TRUE(result.complete);
            std::vector<std::size_t> columns;
            for (const auto &node : result.observations)
                if (node.role == ui::UiRole::Text && node.table_column) columns.push_back(*node.table_column);
            ASSERT_EQ(columns.size(), 16);
            EXPECT_EQ(columns[12], 2); // VRAM stays in its compact row's reserved cell.
            if (frame == 1) previous = columns;
            else EXPECT_EQ(columns, previous);
        }
    }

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
