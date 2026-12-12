#include "editor/workspace/editor_workspace.h"
#include "editor/ui/api/editor_ui/ui_imgui_backend.h"
#include "editor/ui/api/editor_ui/ui_session.h"

#include <gtest/gtest.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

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
                ImGui::NewFrame();
                if (!session_.BeginFrame({.observe = true, .viewport = {
                        .logical_extent = {1280.0F, 720.0F}}}))
                    throw std::runtime_error("headless UI session refused a frame");
                workspace.Render(session_.Context());
                const ui::UiFrameResult result = session_.EndFrame();
                last_mouse_cursor_ = ImGui::GetMouseCursor();
                last_observations_ = result.observations;
                ImGui::Render();
                if (!result.complete)
                    throw std::runtime_error("headless workspace frame did not complete");
            }

            void Frame(const std::function<void(ui::UiContext &)> &build)
            {
                Frame(build, -1.0e6F, -1.0e6F, false);
            }

            void Frame(const std::function<void(ui::UiContext &)> &build,
                       const float mouse_x, const float mouse_y, const bool left_down)
            {
                ImGuiIO &io = ImGui::GetIO();
                io.AddMousePosEvent(mouse_x, mouse_y);
                io.AddMouseButtonEvent(ImGuiMouseButton_Left, left_down);
                ImGui::NewFrame();
                if (!session_.BeginFrame({.observe = true, .viewport = {
                        .logical_extent = {1280.0F, 720.0F}}}))
                    throw std::runtime_error("headless UI session refused a frame");
                build(session_.Context());
                const ui::UiFrameResult result = session_.EndFrame();
                last_mouse_cursor_ = ImGui::GetMouseCursor();
                last_observations_ = result.observations;
                ImGui::Render();
                if (!result.complete)
                    throw std::runtime_error("headless UI frame did not complete");
            }

            ImGuiMouseCursor LastMouseCursor() const noexcept { return last_mouse_cursor_; }
            const std::vector<ui::UiNodeObservation> &LastObservations() const noexcept
            { return last_observations_; }

            std::optional<ui::UiRect> Bounds(ui::UiRole role, const char *label) const
            {
                for (const auto &item : last_observations_)
                    if (item.role == role && item.label == label && item.visible &&
                        item.geometry == ui::UiGeometryProvenance::ActualBackend)
                        return item.bounds;
                return std::nullopt;
            }

            void Drag(EditorWorkspace &workspace, ui::UiVec2 from, ui::UiVec2 to,
                      bool expect_layout_drag = true)
            {
                Frame(workspace, from.x, from.y, false);
                Frame(workspace, from.x, from.y, true);
                Frame(workspace, (from.x + to.x) * 0.5F, (from.y + to.y) * 0.5F, true);
                Frame(workspace, to.x, to.y, true);
                EXPECT_EQ(workspace.LayoutInteractionActive(), expect_layout_drag);
                Frame(workspace, to.x, to.y, false);
                EXPECT_FALSE(workspace.LayoutInteractionActive());
                Frame(workspace, to.x, to.y, false);
            }

        private:
            ImGuiContext *context_ = nullptr;
            ui::UiSession session_;
            ImGuiMouseCursor last_mouse_cursor_ = ImGuiMouseCursor_Arrow;
            std::vector<ui::UiNodeObservation> last_observations_;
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

        void AddConsoleAndDocks(EditorWorkspace &workspace)
        {
            ImGui::GetIO().IniFilename = nullptr;
            AddPanel(workspace, "left.panel", "workspace.left");
            AddPanel(workspace, "right.panel", "workspace.right");
            AddPanel(workspace, "console", "workspace.left");
            workspace.ShowPanel("console");
        }
    }

    TEST(EditorWorkspaceImGuiInteractionTest, FloatingTitleDocksAndReopensInSelectedRegion)
    {
        ImGuiWorkspaceHarness harness;
        EditorWorkspace workspace(MakeInteractionPreset(), "workspace.title.drag");
        AddConsoleAndDocks(workspace);
        ASSERT_TRUE(workspace.Model().Float("console"));
        SetFloatingBounds(workspace, "console", {180.0F, 200.0F, 320.0F, 200.0F});
        harness.Frame(workspace, 320.0F, 210.0F, false);
        const auto window = harness.Bounds(ui::UiRole::Window, "console");
        ASSERT_TRUE(window);
        harness.Drag(workspace, {window->min.x + 140.0F, window->min.y + 9.0F}, {950.0F, 26.0F});
        ASSERT_EQ(workspace.Model().ActivePanel("workspace.right"), "console");
        EXPECT_FALSE(harness.Bounds(ui::UiRole::Window, "console"));
        const auto tab = harness.Bounds(ui::UiRole::Tab, "console");
        ASSERT_TRUE(tab);
        EXPECT_GE(tab->min.x, 640.0F);

        for (bool down : {false, true, false})
            harness.Frame(workspace, tab->max.x - 10.0F, tab->min.y + 14.0F, down);
        ASSERT_FALSE(workspace.Model().FindPanel("console")->open);
        EXPECT_EQ(workspace.Model().ActivePanel("workspace.right"), "right.panel");
        workspace.ShowPanel("console");
        harness.Frame(workspace, 950.0F, 180.0F, false);
        EXPECT_EQ(workspace.Model().ActivePanel("workspace.right"), "console");
        const auto reopened = harness.Bounds(ui::UiRole::Tab, "console");
        ASSERT_TRUE(reopened);
        harness.Drag(workspace, {reopened->min.x + 24.0F, reopened->min.y + 14.0F}, {450.0F, 360.0F});
        const auto detached = harness.Bounds(ui::UiRole::Window, "console");
        ASSERT_TRUE(detached);
        EXPECT_NEAR(detached->max.x - detached->min.x, 320.0F, 1.0F);
        EXPECT_NEAR(detached->max.y - detached->min.y, 200.0F, 1.0F);
        EXPECT_LE(detached->min.y, 360.0F);
        EXPECT_GT(detached->min.y, 330.0F);
    }

    TEST(EditorWorkspaceImGuiInteractionTest, TabReleaseTargetsStripAndDetachesOverBody)
    {
        ImGuiWorkspaceHarness harness;
        EditorWorkspace workspace(MakeInteractionPreset(), "workspace.tab.drag");
        AddConsoleAndDocks(workspace);
        harness.Frame(workspace, 320.0F, 200.0F, false);
        const auto left = harness.Bounds(ui::UiRole::Tab, "console");
        ASSERT_TRUE(left);
        harness.Drag(workspace, {left->min.x + 24.0F, left->min.y + 14.0F}, {920.0F, 24.0F});
        EXPECT_EQ(workspace.Model().ActivePanel("workspace.left"), "left.panel");
        ASSERT_EQ(workspace.Model().ActivePanel("workspace.right"), "console");

        const auto right = harness.Bounds(ui::UiRole::Tab, "console");
        ASSERT_TRUE(right);
        harness.Drag(workspace, {right->min.x + 24.0F, right->min.y + 14.0F}, {320.0F, 360.0F});
        const auto *panel = workspace.Model().FindPanel("console");
        ASSERT_NE(panel, nullptr);
        EXPECT_TRUE(panel->open);
        EXPECT_FALSE(panel->region);
        EXPECT_TRUE(harness.Bounds(ui::UiRole::Window, "console"));
        EXPECT_EQ(workspace.Model().ActivePanel("workspace.left"), "left.panel");
        EXPECT_EQ(workspace.Model().ActivePanel("workspace.right"), "right.panel");
    }

    TEST(EditorWorkspaceImGuiInteractionTest, FloatingBodyAndLockedTitleCannotDock)
    {
        ImGuiWorkspaceHarness harness;
        EditorWorkspace workspace(MakeInteractionPreset(), "workspace.drag.guards");
        AddConsoleAndDocks(workspace);
        ASSERT_TRUE(workspace.Model().Float("console"));
        SetFloatingBounds(workspace, "console", {180.0F, 200.0F, 320.0F, 200.0F});
        ASSERT_TRUE(workspace.Model().SetPanelLocked("console", true));
        harness.Frame(workspace, 320.0F, 210.0F, false);
        const auto window = harness.Bounds(ui::UiRole::Window, "console");
        ASSERT_TRUE(window);
        harness.Drag(workspace, {window->min.x + 140.0F, window->min.y + 9.0F}, {950.0F, 26.0F}, false);
        ASSERT_FALSE(workspace.Model().FindPanel("console")->region);
        ASSERT_TRUE(workspace.Model().SetPanelLocked("console", false));
        harness.Drag(workspace, {window->min.x + 140.0F, window->min.y + 100.0F}, {950.0F, 26.0F}, false);
        EXPECT_FALSE(workspace.Model().FindPanel("console")->region);
        EXPECT_EQ(workspace.Model().ActivePanel("workspace.right"), "right.panel");
        EXPECT_TRUE(harness.Bounds(ui::UiRole::Window, "console"));
    }

    TEST(EditorWorkspaceImGuiInteractionTest, LockedDockKeepsItsTabAndRejectsFloatingTitle)
    {
        ImGuiWorkspaceHarness harness;
        EditorWorkspace workspace(MakeInteractionPreset(), "workspace.dock.lock");
        AddConsoleAndDocks(workspace);
        ASSERT_TRUE(workspace.Model().SetRegionLocked("workspace.left", true));
        harness.Frame(workspace, 320.0F, 200.0F, false);
        const auto tab = harness.Bounds(ui::UiRole::Tab, "console");
        ASSERT_TRUE(tab);
        harness.Drag(workspace, {tab->min.x + 24.0F, tab->min.y + 14.0F}, {920.0F, 360.0F}, false);
        ASSERT_EQ(workspace.Model().ActivePanel("workspace.left"), "console");

        ASSERT_TRUE(workspace.Model().Float("right.panel"));
        SetFloatingBounds(workspace, "right.panel", {760.0F, 200.0F, 320.0F, 200.0F});
        harness.Frame(workspace, 900.0F, 210.0F, false);
        const auto window = harness.Bounds(ui::UiRole::Window, "right.panel");
        ASSERT_TRUE(window);
        harness.Drag(workspace, {window->min.x + 140.0F, window->min.y + 9.0F}, {320.0F, 24.0F});
        EXPECT_FALSE(workspace.Model().FindPanel("right.panel")->region);
        EXPECT_EQ(workspace.Model().ActivePanel("workspace.left"), "console");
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

    TEST(EditorWorkspaceImGuiInteractionTest, SplitterHoverHighlightsAndSetsResizeCursor)
    {
        ImGuiWorkspaceHarness harness;
        EditorWorkspace workspace(MakeInteractionPreset(), "workspace.cursor");
        AddPanel(workspace, "left.panel", "workspace.left");
        AddPanel(workspace, "right.panel", "workspace.right");

        harness.Frame(workspace, 640.0F, 300.0F, false);

        const auto splitter = std::find_if(harness.LastObservations().begin(),
            harness.LastObservations().end(), [](const ui::UiNodeObservation &item)
            { return item.role == ui::UiRole::Splitter; });
        ASSERT_NE(splitter, harness.LastObservations().end());
        EXPECT_TRUE(splitter->hovered);
        EXPECT_EQ(harness.LastMouseCursor(), ImGuiMouseCursor_ResizeEW);
    }

    TEST(EditorWorkspaceImGuiInteractionTest, BackendAcceptsExplicitPointerCursorRequest)
    {
        ImGuiWorkspaceHarness harness;
        harness.Frame([](ui::UiContext &context)
        { context.SetPointerCursor(ui::UiPointerCursor::ResizeHorizontal); });
        EXPECT_EQ(harness.LastMouseCursor(), ImGuiMouseCursor_ResizeEW);
    }

    TEST(EditorWorkspaceImGuiInteractionTest, CanvasReportsSecondaryClickForViewportInput)
    {
        ImGuiContext *const context = ImGui::CreateContext();
        ui::UiSession session(ui::CreateImGuiInlineBackend());
        ImGuiIO &io = ImGui::GetIO();
        io.ConfigInputTrickleEventQueue = false;
        io.DisplaySize = {320.0F, 240.0F};
        io.DeltaTime = 1.0F / 60.0F;
        io.Fonts->AddFontDefault();
        ASSERT_TRUE(io.Fonts->Build());
        ASSERT_TRUE(session.Initialize({.logical_extent = {320.0F, 240.0F}}));

        io.AddMousePosEvent(64.0F, 64.0F);
        io.AddMouseButtonEvent(ImGuiMouseButton_Right, true);
        io.MousePos = {64.0F, 64.0F};
        io.MouseDown[ImGuiMouseButton_Right] = true;
        ui::UiCanvasResult result{};
        {
            ImGui::NewFrame();
            ASSERT_TRUE(session.BeginFrame({.viewport = {.logical_extent = {320.0F, 240.0F}}}));
            {
                auto window = session.Context().Window(
                    {.id = "test.viewport.window", .label = "Viewport",
                     .fixed_geometry = true},
                    {10.0F, 10.0F}, {180.0F, 120.0F});
                result = session.Context().Canvas(
                    {.id = "test.viewport.canvas", .label = "Viewport"},
                    {120.0F, 80.0F}, {});
            }
            EXPECT_TRUE(session.EndFrame().complete);
            ImGui::Render();
        }
        session.Shutdown();
        ImGui::DestroyContext(context);

        EXPECT_TRUE(result.secondary_pressed);
    }

    TEST(EditorWorkspaceImGuiInteractionTest, VirtualListCanClipRowsInsideScrollableTable)
    {
        ImGuiWorkspaceHarness harness;
        EXPECT_NO_THROW(harness.Frame([](ui::UiContext &context)
        {
            auto window = context.Window(
                {.id = "test.virtual-table.window", .label = "Virtual Table",
                 .fixed_geometry = true}, {10.0F, 10.0F}, {420.0F, 300.0F});
            constexpr std::array columns{
                ui::UiTableColumn{"Index"}, ui::UiTableColumn{"Value"}};
            context.Table("test.virtual-table", columns, 220.0F, true, [&]
            {
                context.VirtualList("test.virtual-table.rows", 256, 18.0F, false,
                    [&context](const ui::UiListRange range)
                    {
                        for (std::size_t row = range.first; row < range.last; ++row)
                        {
                            context.TableRow("test.virtual-table.row." + std::to_string(row));
                            context.TableColumn(); context.Text(std::to_string(row));
                            context.TableColumn(); context.Text("clipped row");
                        }
                    });
            });
        }));
    }

    TEST(EditorWorkspaceImGuiInteractionTest, InteractiveCanvasBuildsOverlayFromPointerResult)
    {
        ImGuiContext *const context = ImGui::CreateContext();
        ui::UiSession session(ui::CreateImGuiInlineBackend());
        ImGuiIO &io = ImGui::GetIO();
        io.ConfigInputTrickleEventQueue = false;
        io.DisplaySize = {320.0F, 240.0F};
        io.DeltaTime = 1.0F / 60.0F;
        io.Fonts->AddFontDefault();
        ASSERT_TRUE(io.Fonts->Build());
        ASSERT_TRUE(session.Initialize({.logical_extent = {320.0F, 240.0F}}));

        io.AddMousePosEvent(64.0F, 64.0F);
        io.MousePos = {64.0F, 64.0F};
        bool builder_called = false;
        ui::UiCanvasResult result{};
        ImGui::NewFrame();
        ASSERT_TRUE(session.BeginFrame({.viewport = {.logical_extent = {320.0F, 240.0F}}}));
        {
            auto window = session.Context().Window(
                {.id = "test.interactive.window", .label = "Interactive",
                 .fixed_geometry = true},
                {10.0F, 10.0F}, {180.0F, 120.0F});
            result = session.Context().CanvasInteractive(
                {.id = "test.interactive.canvas", .label = "Interactive Canvas"},
                {120.0F, 80.0F}, [&builder_called](const ui::UiCanvasResult &input)
                {
                    builder_called = true;
                    EXPECT_GT(input.bounds.max.x, input.bounds.min.x);
                    EXPECT_GT(input.bounds.max.y, input.bounds.min.y);
                    return std::vector<ui::UiCanvasPrimitive>{
                        {.kind = ui::UiCanvasPrimitiveKind::Line,
                         .first = {0.0F, 0.5F}, .second = {1.0F, 0.5F},
                         .color = {0.0F, 1.0F, 1.0F, 1.0F}},
                        {.kind = ui::UiCanvasPrimitiveKind::Triangle,
                         .first = {0.25F, 0.25F}, .second = {0.75F, 0.25F},
                         .color = {1.0F, 0.6F, 0.0F, 1.0F},
                         .third = {0.5F, 0.75F}}};
                });
        }
        EXPECT_TRUE(session.EndFrame().complete);
        ImGui::Render();
        session.Shutdown();
        ImGui::DestroyContext(context);

        EXPECT_TRUE(builder_called);
        EXPECT_EQ(result.geometry, ui::UiGeometryProvenance::ActualBackend);
    }
}
