#include "editor/workspace/editor_workspace.h"
#include "editor/workspace/editor_workspace_settings.h"
#include "editor_ui/ui_recording_backend.h"
#include "editor_ui/ui_session.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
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
        EXPECT_EQ(window_ids.size(), 8U);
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
        EXPECT_GT(floated->floating_bounds.width, 0.0F);
        EXPECT_EQ(recovered.ActivePanel("workspace.left"), "left.panel");

        std::error_code ignored;
        std::filesystem::remove(path, ignored);
    }
}
