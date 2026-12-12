#include "editor/ui/component/editor_console_component.h"
#include "editor/ui/api/editor_ui/ui_imgui_backend.h"
#include "editor/ui/api/editor_ui/ui_session.h"
#include "render/render_graph/render_graph_observation.h"

#include <gtest/gtest.h>
#include <imgui.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace kpengine::editor
{
    namespace
    {
        class EditorConsoleInteractionTest : public testing::Test
        {
        protected:
            void SetUp() override
            {
                using namespace runtime::command;
                imgui_ = ImGui::CreateContext();
                auto &io = ImGui::GetIO();
                io.IniFilename = nullptr;
                io.ConfigInputTrickleEventQueue = false;
                io.DisplaySize = {800.0F, 600.0F};
                io.DeltaTime = 1.0F / 60.0F;
                io.Fonts->AddFontDefault();
                ASSERT_TRUE(io.Fonts->Build());
                session_ = std::make_unique<ui::UiSession>(ui::CreateImGuiInlineBackend());
                ASSERT_TRUE(session_->Initialize({.logical_extent = {800.0F, 600.0F}}));
                for (const auto *name : {"render.graph.resource", "render.graph.snapshot"})
                {
                    auto registered = registry_.Register({name, "ConsoleTest", {}, CommandCategory::Test, {}, {},
                        [](const CommandCall &, const CommandContext &)
                        {
                            CommandResult result{CommandStatus::Success, "console test", 0, {}};
                            for (int index = 0; index < 32; ++index)
                                result.data["row." + std::to_string(index)] = std::string("output");
                            return result;
                        }});
                    ASSERT_TRUE(registered.IsSuccess());
                    registrations_.push_back(std::move(registered.registration));
                }
                OpenConsole();
            }

            void OpenConsole()
            {
                console_ = std::make_unique<EditorConsoleComponent>(&registry_, ConsoleSources{
                    .lab = [this] { return progress_; },
                    .graph = [this] { return graph_; }});
                FocusInput();
            }

            void TearDown() override
            {
                console_.reset();
                session_.reset();
                ImGui::DestroyContext(imgui_);
            }

            void Frame()
            {
                ImGui::NewFrame();
                ASSERT_TRUE(session_->BeginFrame({.frame = ++frame_, .observe = true,
                    .viewport = {.logical_extent = {800.0F, 600.0F}}}));
                {
                    auto window = session_->Context().Window(
                        {.id = "console.test", .label = "Console", .fixed_geometry = true},
                        {10.0F, 10.0F}, extent_);
                    console_->DrawContent(session_->Context());
                }
                if (show_other_panel_)
                {
                    auto window = session_->Context().Window(
                        {.id = "other.test", .label = "Inspector", .fixed_geometry = true},
                        {520.0F, 10.0F}, {250.0F, 140.0F});
                    other_text_ = session_->Context().TextInput(
                        {.id = "other.filter", .label = "Filter"}, other_text_).value;
                }
                last_ = session_->EndFrame();
                ASSERT_TRUE(last_.complete);
                ImGui::Render();
            }

            void FocusInput()
            {
                console_->RequestInputFocus();
                Frame();
                Frame();
            }

            void Key(const ImGuiKey key, const ImGuiKey modifier = ImGuiKey_None)
            {
                auto &io = ImGui::GetIO();
                if (modifier != ImGuiKey_None) io.AddKeyEvent(modifier, true);
                io.AddKeyEvent(key, true);
                if (key == ImGuiKey_Tab) io.AddInputCharacter('\t');
                Frame();
                io.AddKeyEvent(key, false);
                if (modifier != ImGuiKey_None) io.AddKeyEvent(modifier, false);
                Frame();
            }

            void Type(const char *text)
            {
                ImGui::GetIO().AddInputCharactersUTF8(text);
                Frame();
            }

            std::optional<ui::UiNodeObservation> Find(const ui::UiRole role,
                                                     const std::string &label = {}) const
            {
                const auto found = std::find_if(last_.observations.begin(), last_.observations.end(),
                    [&](const auto &node) { return node.role == role && (label.empty() || node.label == label); });
                if (found == last_.observations.end()) return std::nullopt;
                return *found;
            }

            void Click(const ui::UiRect bounds)
            {
                auto &io = ImGui::GetIO();
                io.AddMousePosEvent((bounds.min.x + bounds.max.x) * 0.5F,
                                    (bounds.min.y + bounds.max.y) * 0.5F);
                Frame();
                io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
                Frame();
                io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
                Frame();
                Frame();
                Frame();
            }

            void Click(const ui::UiRole role, const std::string &label)
            {
                const auto item = Find(role, label);
                ASSERT_TRUE(item) << label;
                Click(item->bounds);
            }

            void ExpectSelected(const std::string &label) const
            {
                const auto item = Find(ui::UiRole::Selectable, label);
                ASSERT_TRUE(item) << label;
                EXPECT_TRUE(item->selected.value_or(false)) << label;
            }

            void ExpectDraft(const std::string &text) const
            {
                const auto input = Find(ui::UiRole::TextInput, "Command");
                ASSERT_TRUE(input && input->value);
                EXPECT_EQ(std::get<std::string>(*input->value), text);
            }

            void PublishGraph(const std::string &name)
            {
                auto catalog = std::make_shared<render::RenderGraphObservationCatalog>();
                catalog->passes.push_back({.token = 1, .instance_id = name, .name = name});
                auto graph = std::make_shared<render::RenderGraphObservationFrame>();
                graph->catalog = catalog;
                graph->frame_succeeded = true;
                graph->passes.push_back({.token = 1, .outcome = render::RenderGraphPassOutcome::Executed,
                                         .cpu_time_ms = 0.3});
                graph_ = graph;
            }

            render::ShaderLabProgress progress_;
            std::shared_ptr<const render::RenderGraphObservationFrame> graph_;
            bool show_other_panel_ = false;
            std::string other_text_;
            std::string clipboard_;
            ui::UiVec2 extent_{480.0F, 260.0F};
            ImGuiContext *imgui_ = nullptr;
            runtime::command::CommandRegistry registry_;
            std::vector<runtime::command::CommandRegistration> registrations_;
            std::unique_ptr<EditorConsoleComponent> console_;
            std::unique_ptr<ui::UiSession> session_;
            ui::UiFrameResult last_;
            std::uint64_t frame_ = 0;
        };
    }

    TEST_F(EditorConsoleInteractionTest, TypingShowsMatchesAndCtrlSpaceFillsUniqueCommand)
    {
        Type("render.graph.");
        EXPECT_TRUE(Find(ui::UiRole::Selectable, "render.graph.resource"));
        EXPECT_TRUE(Find(ui::UiRole::Selectable, "render.graph.snapshot"));
        ExpectDraft("render.graph.");

        Type("sn");
        EXPECT_FALSE(Find(ui::UiRole::Selectable, "render.graph.resource"));
        EXPECT_TRUE(Find(ui::UiRole::Selectable, "render.graph.snapshot"));
        Key(ImGuiKey_Space, ImGuiMod_Ctrl);
        ExpectDraft("render.graph.snapshot");
    }

    TEST_F(EditorConsoleInteractionTest, CompletionUsesLiveCaretAndPreservesFollowingArguments)
    {
        Type("render.graph.sn x");
        Key(ImGuiKey_LeftArrow);
        Key(ImGuiKey_LeftArrow);
        Key(ImGuiKey_Space, ImGuiMod_Ctrl);
        ExpectDraft("render.graph.snapshot x");
        Type("!");
        ExpectDraft("render.graph.snapshot! x");
    }

    TEST_F(EditorConsoleInteractionTest, TabCyclesInBothDirectionsAndRestoresEditableDraft)
    {
        Type("render.graph.s");
        Key(ImGuiKey_Tab);
        ExpectSelected("Shader Lab");
        EXPECT_FALSE(Find(ui::UiRole::TextInput, "Command"));
        Key(ImGuiKey_Tab);
        ExpectSelected("Render Graph");
        Key(ImGuiKey_Tab);
        ExpectSelected("CLI");
        ExpectDraft("render.graph.s");
        Type("n");
        ExpectDraft("render.graph.sn");

        Key(ImGuiKey_Tab, ImGuiMod_Shift);
        ExpectSelected("Render Graph");
        Key(ImGuiKey_Tab, ImGuiMod_Shift);
        ExpectSelected("Shader Lab");
        Key(ImGuiKey_Tab, ImGuiMod_Shift);
        ExpectSelected("CLI");
        ExpectDraft("render.graph.sn");
    }

    TEST_F(EditorConsoleInteractionTest, ShortcutsIgnoreAnotherFocusedPanel)
    {
        Type("render.graph.sn");
        show_other_panel_ = true;
        Frame();
        Click(ui::UiRole::TextInput, "Filter");
        Type("inspector");
        ASSERT_EQ(other_text_, "inspector");
        Key(ImGuiKey_Space, ImGuiMod_Ctrl);
        Key(ImGuiKey_Tab);
        ExpectSelected("CLI");
        ExpectDraft("render.graph.sn");
    }

    TEST_F(EditorConsoleInteractionTest, ClickedGraphToolKeepsHeldSnapshotUntilResume)
    {
        PublishGraph("raster/lighting");
        Click(ui::UiRole::Selectable, "Render Graph");
        ExpectSelected("Render Graph");
        ASSERT_TRUE(Find(ui::UiRole::Selectable, "raster/lighting"));
        Click(ui::UiRole::Button, "Hold");
        PublishGraph("raster/ssao");
        Frame();
        EXPECT_TRUE(Find(ui::UiRole::Selectable, "raster/lighting"));
        EXPECT_FALSE(Find(ui::UiRole::Selectable, "raster/ssao"));
        Click(ui::UiRole::Selectable, "raster/lighting");
        EXPECT_TRUE(Find(ui::UiRole::Button, "Resources"));
        Click(ui::UiRole::Button, "Back");
        Click(ui::UiRole::Button, "Resume");
        EXPECT_FALSE(Find(ui::UiRole::Selectable, "raster/lighting"));
        EXPECT_TRUE(Find(ui::UiRole::Selectable, "raster/ssao"));
        Click(ui::UiRole::Selectable, "CLI");
        Type("help");
        ExpectDraft("help");
    }

    TEST_F(EditorConsoleInteractionTest, AgentProgressFollowsDrawsAndKeepsQualitySeparateFromTiming)
    {
        using History = std::vector<render::ShaderLabExperimentSummary>;
        render::ShaderLabExperimentSummary entry{
            .experiment = 4, .fixture = 1, .operation = "run", .initiator = "agent",
            .state = "recording", .candidate = "ao.radius1", .policy = "quick"};
        progress_ = {.experiment = 4, .fixture = 1, .busy = true, .operation = "run",
            .phase = "measuring", .arm = "b", .step = 2, .steps = 2, .warmup = 16,
            .warmup_total = 16, .measured = 4, .measured_total = 8,
            .history = std::make_shared<const History>(History{entry})};
        OpenConsole();
        ExpectSelected("Shader Lab");
        EXPECT_TRUE(Find(ui::UiRole::Text, "agent"));
        EXPECT_TRUE(std::any_of(last_.observations.begin(), last_.observations.end(),
            [](const auto &node) { return node.label.ends_with("Samples 4/8"); }));
        EXPECT_FALSE(Find(ui::UiRole::Button, "Copy JSON"));
        entry.state = "completed";
        entry.terminal = true;
        entry.verdict = "inconclusive";
        entry.report_json = std::make_shared<const std::string>(R"({
            "error":{"changed":42,"max_code":9},"quality":"review_required",
            "a":{"gpu_p50_ms":1.0},"b":{"gpu_p50_ms":0.5},"performance":"diagnostic_only"})");
        progress_ = {.history = std::make_shared<const History>(History{entry})};
        Frame();
        EXPECT_TRUE(Find(ui::UiRole::Text, "Review image quality   42 pixels changed   max error 9 codes"));
        EXPECT_TRUE(Find(ui::UiRole::Text, "GPU p50   A 1.000 ms   B 0.500 ms   diagnostic only"));
        EXPECT_TRUE(Find(ui::UiRole::Button, "Copy JSON"));
    }

    TEST_F(EditorConsoleInteractionTest, LabOpensWithHistoryAndCopiesPinnedReportUntilFollow)
    {
        auto &platform = ImGui::GetPlatformIO();
        platform.Platform_ClipboardUserData = &clipboard_;
        platform.Platform_SetClipboardTextFn = [](ImGuiContext *, const char *text)
        {
            *static_cast<std::string *>(ImGui::GetPlatformIO().Platform_ClipboardUserData) = text;
        };
        using History = std::vector<render::ShaderLabExperimentSummary>;
        History entries;
        const auto publish = [&](std::uint64_t id)
        {
            entries.push_back({.experiment = id, .operation = "run", .initiator = "agent",
                               .state = "completed", .case_id = "gi.compose.confidence", .terminal = true,
                               .report_json = std::make_shared<const std::string>(
                                   "{\"experiment\":" + std::to_string(id) + "}")});
            progress_.experiment = id;
            progress_.history = std::make_shared<const History>(entries);
            ++progress_.revision;
        };
        publish(1);
        publish(2);
        OpenConsole();
        ExpectSelected("Shader Lab");
        ExpectSelected("#2");
        Key(ImGuiKey_Tab);
        ExpectSelected("Render Graph");
        Key(ImGuiKey_Tab, ImGuiMod_Shift);
        ExpectSelected("Shader Lab");
        Click(ui::UiRole::Selectable, "#1");
        publish(3);
        Frame();
        ExpectSelected("#1");
        Click(ui::UiRole::Button, "Copy JSON");
        EXPECT_EQ(clipboard_, R"({"experiment":1})");
        Click(ui::UiRole::Button, "Follow");
        ExpectSelected("#3");
        EXPECT_FALSE(Find(ui::UiRole::Button, "Follow"));
        Click(ui::UiRole::Button, "Copy JSON");
        EXPECT_EQ(clipboard_, R"({"experiment":3})");
    }

    TEST_F(EditorConsoleInteractionTest, ClickFillsCommandAndOutputCannotHideNextSuggestions)
    {
        Type("render.graph.");
        const auto candidate = Find(ui::UiRole::Selectable, "render.graph.snapshot");
        ASSERT_TRUE(candidate);
        Click(candidate->bounds);
        auto input = Find(ui::UiRole::TextInput);
        ASSERT_TRUE(input);
        ASSERT_TRUE(input->value);
        EXPECT_EQ(std::get<std::string>(*input->value), "render.graph.snapshot");
        Key(ImGuiKey_Enter);
        ASSERT_TRUE(Find(ui::UiRole::VirtualList));

        extent_ = {280.0F, 220.0F};
        FocusInput();
        Type("render.graph.");
        input = Find(ui::UiRole::TextInput);
        const auto next_candidate = Find(ui::UiRole::Selectable, "render.graph.snapshot");
        ASSERT_TRUE(input);
        ASSERT_TRUE(input->value);
        ASSERT_TRUE(next_candidate);
        EXPECT_LT(input->bounds.min.y, 200.0F);
        EXPECT_LT(next_candidate->bounds.max.y, 220.0F);
        EXPECT_GT(next_candidate->bounds.max.x, next_candidate->bounds.min.x);
    }
}
