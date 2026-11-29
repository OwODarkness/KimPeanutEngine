#include "editor/ui/component/editor_console_component.h"
#include "editor/ui/api/editor_ui/ui_imgui_backend.h"
#include "editor/ui/api/editor_ui/ui_session.h"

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
                console_ = std::make_unique<EditorConsoleComponent>(&registry_);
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

            void Key(const ImGuiKey key)
            {
                ImGui::GetIO().AddKeyEvent(key, true);
                Frame();
                ImGui::GetIO().AddKeyEvent(key, false);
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

    TEST_F(EditorConsoleInteractionTest, TypingShowsMatchesAndTabFillsUniqueCommand)
    {
        Type("render.graph.");
        EXPECT_TRUE(Find(ui::UiRole::Selectable, "render.graph.resource"));
        EXPECT_TRUE(Find(ui::UiRole::Selectable, "render.graph.snapshot"));
        auto input = Find(ui::UiRole::TextInput);
        ASSERT_TRUE(input);
        ASSERT_TRUE(input->value);
        EXPECT_EQ(std::get<std::string>(*input->value), "render.graph.");

        Type("sn");
        EXPECT_FALSE(Find(ui::UiRole::Selectable, "render.graph.resource"));
        EXPECT_TRUE(Find(ui::UiRole::Selectable, "render.graph.snapshot"));
        Key(ImGuiKey_Tab);
        input = Find(ui::UiRole::TextInput);
        ASSERT_TRUE(input);
        ASSERT_TRUE(input->value);
        EXPECT_EQ(std::get<std::string>(*input->value), "render.graph.snapshot");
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
