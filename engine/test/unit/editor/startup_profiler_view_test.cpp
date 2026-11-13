#include "editor/startup/startup_profiler_view.h"
#include "editor/startup/startup_loading_view.h"
#include "editor/startup/startup_loading_view_model.h"

#include "editor_ui/ui_recording_backend.h"
#include "editor_ui/ui_session.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>

namespace kpengine::editor::startup
{
    TEST(StartupProfilerViewTest, UsesNeutralControlsAndPublishesCurrentStartupFacts)
    {
        runtime::StartupSnapshot snapshot{};
        snapshot.phase = runtime::StartupPhase::LoadingAssets;
        snapshot.asset.emplace();
        snapshot.asset->summary.operations_started = 1;
        snapshot.asset->summary.operations_succeeded = 1;
        snapshot.asset->completed_operations.push_back({
            .display_path = "assets/example.kpat",
            .completion_index = 1,
            .state = asset::AssetLoadState::Succeeded,
            .timing = {.source_load_us = 1250, .inclusive_elapsed_us = 2000},
        });

        auto backend = std::make_unique<ui::UiRecordingBackend>();
        auto *const recording = backend.get();
        ui::UiSession session(std::move(backend));
        ASSERT_TRUE(session.Initialize({}));
        ASSERT_TRUE(session.BeginFrame({}));
        ASSERT_TRUE(session.Context().BeginWindow(
            {.id = ui::StableUiNodeId("startup.profiler.test"),
             .role = ui::UiRole::Window,
             .label = "Startup Profiler"}));

        StartupProfilerView view([snapshot] { return snapshot; }, nullptr);
        view.Draw(session.Context());
        session.Context().EndWindow();
        const ui::UiFrameResult frame = session.EndFrame();

        EXPECT_TRUE(frame.complete);
        EXPECT_EQ(view.LastSnapshot().phase, runtime::StartupPhase::LoadingAssets);
        bool has_type_toggle = false;
        bool has_sort_control = false;
        for (const ui::UiOperation &operation : recording->Operations())
        {
            if (operation.kind != ui::UiOperation::Kind::Control)
                continue;
            has_type_toggle |= operation.control.id ==
                ui::StableUiNodeId("startup.profiler.asset_types.toggle");
            has_sort_control |= operation.control.id ==
                ui::StableUiNodeId("startup.profiler.sort.total");
        }
        EXPECT_TRUE(has_type_toggle);
        EXPECT_TRUE(has_sort_control);
        session.Shutdown();
    }

    TEST(StartupLoadingViewTest, DrawsAnimatedScreenThroughCanvasWithBloomSources)
    {
        auto backend = std::make_unique<ui::UiRecordingBackend>();
        auto *const recording = backend.get();
        ui::UiSession session(std::move(backend));
        ASSERT_TRUE(session.Initialize({.logical_extent = {1440.0F, 900.0F}}));
        ASSERT_TRUE(session.BeginFrame({.viewport = {
            .logical_extent = {1440.0F, 900.0F}, .logical_origin = {0.0F, 0.0F}}}));

        StartupLoadingView view;
        runtime::StartupSnapshot startup{};
        startup.phase = runtime::StartupPhase::LoadingAssets;
        const EditorLoadingViewModel model = BuildEditorLoadingViewModel(startup);
        view.Draw(session.Context(), model, true);
        const ui::UiFrameResult frame = session.EndFrame();

        ASSERT_TRUE(frame.complete);
        const auto canvas = std::find_if(recording->Operations().begin(),
            recording->Operations().end(), [](const ui::UiOperation &operation)
            { return operation.kind == ui::UiOperation::Kind::Canvas; });
        ASSERT_NE(canvas, recording->Operations().end());
        EXPECT_GT(canvas->canvas_primitives.size(), 100U);
        EXPECT_TRUE(std::any_of(canvas->canvas_primitives.begin(),
            canvas->canvas_primitives.end(), [](const ui::UiCanvasPrimitive &primitive)
            { return primitive.emission_strength > 0.0F; }));
        session.Shutdown();
    }
}
