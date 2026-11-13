#include "editor/workspace/editor_workspace.h"
#include "editor/workspace/editor_workspace_settings.h"
#include "editor_ui/ui_recording_backend.h"
#include "editor_ui/ui_session.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <unordered_set>

namespace kpengine::editor
{
    namespace
    {
        WorkspaceLayoutPreset MakePreset()
        {
            return {
                .regions = {{"workspace.left", "Left"}, {"workspace.right", "Right"}},
                .splits = {{"workspace.root", WorkspaceAxis::Horizontal, 0.5F,
                            100.0F, 100.0F, -1, -2}},
                .root = 0,
            };
        }

        class RecordingSession final
        {
        public:
            RecordingSession()
                : backend_(std::make_unique<ui::UiRecordingBackend>()),
                  backend_view_(backend_.get()), session_(std::move(backend_))
            {
                EXPECT_TRUE(session_.Initialize({.logical_extent = {1280.0F, 720.0F}}));
            }

            ui::UiFrameResult Render(EditorWorkspace &first, EditorWorkspace *second = nullptr)
            {
                if (!session_.BeginFrame({.observe = true,
                    .viewport = {.logical_extent = {1280.0F, 720.0F}}}))
                    throw std::runtime_error("recording session refused to begin a frame");
                first.Render(session_.Context());
                if (second != nullptr) second->Render(session_.Context());
                return session_.EndFrame();
            }

            const ui::UiRecordingBackend &Backend() const noexcept { return *backend_view_; }

        private:
            std::unique_ptr<ui::UiRecordingBackend> backend_;
            ui::UiRecordingBackend *backend_view_ = nullptr;
            ui::UiSession session_;
        };
    }

    TEST(EditorWorkspaceTest, DuplicatePanelRegistrationLeavesExistingPanelAndDrawOwnerIntact)
    {
        EditorWorkspace workspace(MakePreset(), "workspace.duplicate");
        int original_draws = 0;
        int rejected_draws = 0;
        ASSERT_TRUE(workspace.AddPanel("panel", "Panel", "workspace.left",
            [&original_draws](ui::UiContext &context)
            {
                ++original_draws;
                context.Text("original panel");
            }));
        EXPECT_FALSE(workspace.AddPanel("panel", "Replacement", "workspace.right",
            [&rejected_draws](ui::UiContext &context)
            {
                ++rejected_draws;
                context.Text("replacement panel");
            }));

        RecordingSession session;
        const ui::UiFrameResult frame = session.Render(workspace);

        EXPECT_TRUE(frame.complete);
        EXPECT_EQ(original_draws, 1);
        EXPECT_EQ(rejected_draws, 0);
        EXPECT_TRUE(std::any_of(frame.observations.begin(), frame.observations.end(),
            [](const ui::UiNodeObservation &node) { return node.label == "Panel"; }));
        EXPECT_FALSE(std::any_of(frame.observations.begin(), frame.observations.end(),
            [](const ui::UiNodeObservation &node) { return node.label == "Replacement"; }));
    }

    TEST(EditorWorkspaceTest, EmptyOptionalRegionRendersWithoutAFeaturePanel)
    {
        EditorWorkspace workspace(MakePreset(), "workspace.optional");
        ASSERT_TRUE(workspace.AddPanel("panel", "Panel", "workspace.left",
            [](ui::UiContext &context) { context.Text("available"); }));

        RecordingSession session;
        const ui::UiFrameResult frame = session.Render(workspace);

        EXPECT_TRUE(frame.complete);
        EXPECT_TRUE(std::any_of(frame.observations.begin(), frame.observations.end(),
            [](const ui::UiNodeObservation &node)
            { return node.label == "Right" && node.role == ui::UiRole::Window; }));
    }

    TEST(EditorWorkspaceTest, ExplicitAreaReservesSpaceForAdjacentHostContent)
    {
        EditorWorkspace workspace(MakePreset(), "workspace.area");
        ASSERT_TRUE(workspace.AddPanel("panel", "Panel", "workspace.left",
            [](ui::UiContext &context) { context.Text("panel"); }));

        ui::UiSession session{std::make_unique<ui::UiRecordingBackend>()};
        ASSERT_TRUE(session.Initialize({.logical_extent = {1280.0F, 720.0F}}));
        ASSERT_TRUE(session.BeginFrame({.observe = true,
            .viewport = {.logical_extent = {1280.0F, 720.0F}}}));
        workspace.Render(session.Context(), {100.0F, 50.0F, 800.0F, 600.0F});
        const ui::UiFrameResult frame = session.EndFrame();

        ASSERT_TRUE(frame.complete);
        const ui::UiWorkspaceSnapshot snapshot = workspace.Snapshot();
        const auto left = std::find_if(snapshot.regions.begin(), snapshot.regions.end(),
            [](const ui::UiWorkspaceRegionSnapshot &region)
            { return region.id == "workspace.left"; });
        ASSERT_NE(left, snapshot.regions.end());
        ASSERT_TRUE(left->has_bounds);
        EXPECT_FLOAT_EQ(left->bounds.min.x, 100.0F);
        EXPECT_FLOAT_EQ(left->bounds.min.y, 50.0F);
        EXPECT_FLOAT_EQ(left->bounds.max.y, 650.0F);
    }

    TEST(EditorWorkspaceTest, UpdateCallbackRunsForClosedAndVisiblePanels)
    {
        EditorWorkspace workspace(MakePreset(), "workspace.update");
        std::vector<bool> visibility;
        ASSERT_TRUE(workspace.AddPanel("panel", "Panel", "workspace.left",
            [](ui::UiContext &context) { context.Text("panel"); },
            [&visibility](const bool visible) { visibility.push_back(visible); }));

        RecordingSession session;
        ASSERT_TRUE(session.Render(workspace).complete);
        workspace.Model().SetOpen("panel", false);
        ASSERT_TRUE(session.Render(workspace).complete);
        workspace.ShowPanel("panel");
        ASSERT_TRUE(session.Render(workspace).complete);

        ASSERT_EQ(visibility.size(), 3U);
        EXPECT_TRUE(visibility[0]);
        EXPECT_FALSE(visibility[1]);
        EXPECT_TRUE(visibility[2]);
    }

    TEST(EditorWorkspaceTest, ShowFloatingPanelRequestsWindowFocus)
    {
        EditorWorkspace workspace(MakePreset(), "workspace.focus");
        ASSERT_TRUE(workspace.AddPanel("panel", "Panel", "workspace.left",
            [](ui::UiContext &context) { context.Text("panel"); }));
        ASSERT_TRUE(workspace.Model().Float("panel"));
        workspace.ShowPanel("panel");

        RecordingSession session;
        const ui::UiFrameResult frame = session.Render(workspace);
        ASSERT_TRUE(frame.complete);
        const auto floating = std::find_if(session.Backend().Operations().begin(),
            session.Backend().Operations().end(), [](const ui::UiOperation &operation)
            {
                return operation.kind == ui::UiOperation::Kind::BeginWindow &&
                       operation.control.label == "Panel";
            });
        ASSERT_NE(floating, session.Backend().Operations().end());
        EXPECT_TRUE(floating->control.request_focus);
    }

    TEST(EditorWorkspaceTest, FloatingPanelsCanBeRegisteredWithoutAHomeDock)
    {
        EditorWorkspace workspace(MakePreset(), "workspace.no_home");
        ASSERT_TRUE(workspace.AddPanel("panel", "Panel", std::nullopt,
            [](ui::UiContext &context) { context.Text("panel"); }));
        ASSERT_TRUE(workspace.Model().SetOpen("panel", false));
        const WorkspacePanelState *const panel = workspace.Model().FindPanel("panel");
        ASSERT_NE(panel, nullptr);
        EXPECT_FALSE(panel->region.has_value());
    }

    TEST(EditorWorkspaceTest, DeferredCloseWaitsForPanelOwnerDecision)
    {
        EditorWorkspace workspace(MakePreset(), "workspace.close");
        EditorPanelCloseDecision poll_decision = EditorPanelCloseDecision::Defer;
        int close_requests = 0;
        ASSERT_TRUE(workspace.AddPanel("panel", "Panel", "workspace.left",
            [](ui::UiContext &context) { context.Text("panel"); }, {},
            [&close_requests]
            {
                ++close_requests;
                return EditorPanelCloseDecision::Defer;
            },
            [&poll_decision] { return poll_decision; }));

        workspace.ClosePanel("panel");
        EXPECT_EQ(close_requests, 1);
        ASSERT_NE(workspace.Model().FindPanel("panel"), nullptr);
        EXPECT_TRUE(workspace.Model().FindPanel("panel")->open);
        RecordingSession session;
        ASSERT_TRUE(session.Render(workspace).complete);
        EXPECT_TRUE(workspace.Model().FindPanel("panel")->open);

        poll_decision = EditorPanelCloseDecision::Accept;
        ASSERT_TRUE(session.Render(workspace).complete);
        EXPECT_FALSE(workspace.Model().FindPanel("panel")->open);
    }

    TEST(EditorWorkspaceTest, TwoInstancesWithTheSamePanelIdsHaveIsolatedUiIdentities)
    {
        EditorWorkspace first(MakePreset(), "workspace.first");
        EditorWorkspace second(MakePreset(), "workspace.second");
        int first_draws = 0;
        int second_draws = 0;
        ASSERT_TRUE(first.AddPanel("shared.panel", "Shared", "workspace.left",
            [&first_draws](ui::UiContext &context)
            {
                ++first_draws;
                context.Text("first instance");
            }));
        ASSERT_TRUE(second.AddPanel("shared.panel", "Shared", "workspace.left",
            [&second_draws](ui::UiContext &context)
            {
                ++second_draws;
                context.Text("second instance");
            }));

        RecordingSession session;
        const ui::UiFrameResult frame = session.Render(first, &second);
        std::unordered_set<ui::UiNodeId> window_ids;
        for (const ui::UiOperation &operation : session.Backend().Operations())
        {
            if (operation.kind != ui::UiOperation::Kind::BeginWindow) continue;
            EXPECT_TRUE(window_ids.insert(operation.control.id).second);
        }

        EXPECT_TRUE(frame.complete);
        EXPECT_EQ(first_draws, 1);
        EXPECT_EQ(second_draws, 1);
        EXPECT_EQ(window_ids.size(), 6U);
    }

    TEST(EditorWorkspaceSettingsTest, ExistingLayoutCanBeReplacedAndRestored)
    {
        const auto unique = std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count());
        const std::filesystem::path path =
            std::filesystem::current_path() / ("workspace-layout-" + unique + ".json");

        EditorWorkspaceModel model(MakePreset());
        ASSERT_TRUE(model.AddPanel("left.panel", "Left", "workspace.left"));
        ASSERT_TRUE(model.AddPanel("right.panel", "Right", "workspace.right"));
        model.Resolve({10.0F, 20.0F, 1200.0F, 700.0F});
        ASSERT_TRUE(model.Select("left.panel"));
        ASSERT_TRUE(model.MoveToRegion("right.panel", "workspace.left"));
        ASSERT_TRUE(model.Float("right.panel"));
        ASSERT_TRUE(model.SetPanelLocked("right.panel", true));
        ASSERT_TRUE(model.SetRegionLocked("workspace.left", true));
        EXPECT_FALSE(model.MoveToRegion("right.panel", "workspace.right"));
        EXPECT_FALSE(model.Float("right.panel"));
        EXPECT_FALSE(model.MoveToRegion("left.panel", "workspace.right"));
        model.SetSplitFraction("workspace.root", 0.62F);
        model.Resolve({10.0F, 20.0F, 1200.0F, 700.0F});
        const WorkspaceLayoutState expected = model.CaptureLayoutState();

        ASSERT_NO_THROW(WriteWorkspaceLayoutState(path.string(), "workspace.test", expected));
        WorkspaceLayoutState updated = expected;
        updated.split_fractions.front().second = 0.58F;
        ASSERT_NO_THROW(WriteWorkspaceLayoutState(path.string(), "workspace.test", updated));

        std::string diagnostic;
        const WorkspaceLayoutState restored = ReadWorkspaceLayoutState(
            path.string(), "workspace.test", &diagnostic);
        EXPECT_TRUE(diagnostic.empty());
        ASSERT_FALSE(restored.split_fractions.empty());
        EXPECT_FLOAT_EQ(restored.split_fractions.front().second, 0.58F);
        EXPECT_EQ(restored.panels.size(), updated.panels.size());

        EditorWorkspaceModel recovered(MakePreset());
        ASSERT_TRUE(recovered.AddPanel("left.panel", "Left", "workspace.left"));
        ASSERT_TRUE(recovered.AddPanel("right.panel", "Right", "workspace.right"));
        ASSERT_TRUE(recovered.ApplyLayoutState(restored));
        const WorkspacePanelState *const floated = recovered.FindPanel("right.panel");
        ASSERT_NE(floated, nullptr);
        EXPECT_FALSE(floated->region.has_value());
        EXPECT_TRUE(recovered.IsLocked("right.panel"));
        EXPECT_TRUE(recovered.IsLocked("left.panel"));
        EXPECT_TRUE(recovered.IsRegionLocked("workspace.left"));
        EXPECT_GT(floated->floating_bounds.width, 0.0F);
        EXPECT_EQ(recovered.ActivePanel("workspace.left"), "left.panel");

        std::error_code ignored;
        std::filesystem::remove(path, ignored);
    }

    TEST(EditorWorkspaceSettingsTest, LegacyLayoutsDefaultMissingLocksToUnlocked)
    {
        const auto unique = std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count());
        const std::filesystem::path path =
            std::filesystem::current_path() / ("workspace-layout-legacy-" + unique + ".json");
        {
            std::ofstream file(path);
            ASSERT_TRUE(file.is_open());
            file << R"({"version":1,"workspace":"workspace.legacy","splits":{},"panels":[{"id":"panel","open":true,"region":"workspace.left","bounds":[0,0,0,0]}],"active_tabs":{"workspace.left":"panel"}})";
        }

        const WorkspaceLayoutState restored =
            ReadWorkspaceLayoutState(path.string(), "workspace.legacy");
        EditorWorkspaceModel model(MakePreset());
        ASSERT_TRUE(model.AddPanel("panel", "Panel", "workspace.left"));
        ASSERT_TRUE(model.ApplyLayoutState(restored));
        EXPECT_FALSE(model.IsLocked("panel"));
        EXPECT_FALSE(model.IsRegionLocked("workspace.left"));

        std::error_code ignored;
        std::filesystem::remove(path, ignored);
    }
}
