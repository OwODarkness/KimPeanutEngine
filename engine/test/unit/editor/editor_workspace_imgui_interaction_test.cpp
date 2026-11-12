#include "editor/workspace/editor_workspace.h"
#include "editor/ui/api/editor_ui/ui_imgui_backend.h"
#include "editor/ui/api/editor_ui/ui_session.h"

#include <gtest/gtest.h>
#include <imgui.h>

#include <algorithm>
#include <memory>
#include <stdexcept>

namespace kpengine::editor
{
    namespace
    {
        WorkspaceLayoutPreset MakeInteractionPreset()
        {
            return {
                .regions = {{"workspace.left", "Left"}, {"workspace.right", "Right"}},
                .splits = {{"workspace.root", WorkspaceAxis::Horizontal, 0.5F,
                            100.0F, 100.0F, -1, -2}},
                .root = 0,
            };
        }

        class ImGuiWorkspaceHarness final
        {
        public:
            ImGuiWorkspaceHarness()
                : context_(ImGui::CreateContext()),
                  session_(ui::CreateImGuiInlineBackend())
            {
                ImGuiIO &io = ImGui::GetIO();
                io.ConfigInputTrickleEventQueue = false;
                io.DisplaySize = {1280.0F, 720.0F};
                io.DeltaTime = 1.0F / 60.0F;
                io.Fonts->AddFontDefault();
                if (!io.Fonts->Build())
                    throw std::runtime_error("could not build the headless ImGui font atlas");
                if (!session_.Initialize({.logical_extent = {1280.0F, 720.0F}}))
                    throw std::runtime_error("could not initialize the headless UI session");
            }

            ~ImGuiWorkspaceHarness()
            {
                session_.Shutdown();
                ImGui::DestroyContext(context_);
            }

            void Frame(EditorWorkspace &workspace, const float mouse_x, const float mouse_y,
                       const bool left_down)
            {
                ImGuiIO &io = ImGui::GetIO();
                io.AddMousePosEvent(mouse_x, mouse_y);
                io.AddMouseButtonEvent(ImGuiMouseButton_Left, left_down);
                io.MouseDown[ImGuiMouseButton_Left] = left_down;
                ImGui::NewFrame();
                if (!session_.BeginFrame({.observe = true, .viewport = {
                        .logical_extent = {1280.0F, 720.0F}}}))
                    throw std::runtime_error("headless UI session refused a frame");
                workspace.Render(session_.Context());
                const ui::UiFrameResult result = session_.EndFrame();
                ImGui::Render();
                if (!result.complete)
                    throw std::runtime_error("headless workspace frame did not complete");
            }

        private:
            ImGuiContext *context_ = nullptr;
            ui::UiSession session_;
        };

        void AddPanel(EditorWorkspace &workspace, const char *id, const char *region)
        {
            ASSERT_TRUE(workspace.AddPanel(id, id, region,
                [id](ui::UiContext &context) { context.Text(id); }));
        }

        void SetFloatingBounds(EditorWorkspace &workspace, const char *id,
                               const WorkspaceRect bounds)
        {
            WorkspaceLayoutState state = workspace.CaptureLayoutState();
            const auto panel = std::find_if(state.panels.begin(), state.panels.end(),
                [id](const WorkspacePanelLayoutState &entry) { return entry.id == id; });
            ASSERT_NE(panel, state.panels.end());
            panel->region.reset();
            panel->floating_bounds = bounds;
            ASSERT_TRUE(workspace.ApplyLayoutState(state));
        }

        float SplitFraction(const EditorWorkspace &workspace, const char *id)
        {
            const WorkspaceLayoutState state = workspace.CaptureLayoutState();
            const auto split = std::find_if(state.split_fractions.begin(), state.split_fractions.end(),
                [id](const auto &entry) { return entry.first == id; });
            return split == state.split_fractions.end() ? -1.0F : split->second;
        }
    }

    TEST(EditorWorkspaceImGuiInteractionTest, AllFloatingWindowsOccludeSplitters)
    {
        ImGuiWorkspaceHarness harness;
        EditorWorkspace workspace(MakeInteractionPreset(), "workspace.occlusion");
        AddPanel(workspace, "left.panel", "workspace.left");
        AddPanel(workspace, "right.panel", "workspace.right");
        ASSERT_TRUE(workspace.Model().Float("left.panel"));
        ASSERT_TRUE(workspace.Model().Float("right.panel"));
        SetFloatingBounds(workspace, "left.panel", {590.0F, 240.0F, 240.0F, 220.0F});
        SetFloatingBounds(workspace, "right.panel", {560.0F, 220.0F, 260.0F, 220.0F});

        const float original = SplitFraction(workspace, "workspace.root");
        harness.Frame(workspace, 640.0F, 320.0F, false);
        harness.Frame(workspace, 640.0F, 320.0F, true);
        harness.Frame(workspace, 690.0F, 320.0F, true);
        harness.Frame(workspace, 690.0F, 320.0F, false);

        EXPECT_FLOAT_EQ(SplitFraction(workspace, "workspace.root"), original);
    }
}
