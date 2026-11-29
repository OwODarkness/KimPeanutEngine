#include <gtest/gtest.h>

#include <utility>
#include <string>
#include <vector>

#include "command/editor/command_console_model.h"

using namespace kpengine::runtime::command;

namespace
{
    CommandDesc CompletionCommand(std::string name)
    {
        return {std::move(name), "ConsoleTest", {}, CommandCategory::Test, {}, {},
            [](const CommandCall &, const CommandContext &)
            { return CommandResult{CommandStatus::Success, {}, 0, {}}; }};
    }
}

TEST(CommandConsoleModelTest, CompletesExecutesAndRecallsCommands)
{
    CommandRegistry registry;
    CommandDesc descriptor{"test.console", "ConsoleTest", {}, CommandCategory::Test, {}, {},
        [](const CommandCall &, const CommandContext &)
        { return CommandResult{CommandStatus::Success, "executed", 0, {}}; }};
    const auto registration = registry.Register(std::move(descriptor));
    ASSERT_TRUE(registration.IsSuccess());

    CommandConsoleModel model(&registry);
    auto completed = model.HandleInput(ConsoleInputEvent::Complete, "test.con", 8);
    ASSERT_TRUE(completed.has_value());
    EXPECT_EQ(completed->text, "test.console");

    model.Submit(completed->text);
    ASSERT_GE(model.Output().size(), 2u);
    EXPECT_EQ(model.Output()[0], "> test.console");
    EXPECT_EQ(model.Output()[1], "[success] executed");

    auto recalled = model.HandleInput(ConsoleInputEvent::HistoryPrevious, "", 0);
    ASSERT_TRUE(recalled.has_value());
    EXPECT_EQ(recalled->text, "test.console");
}

TEST(CommandConsoleModelTest, SuggestsDottedCommandsWhileTypingWithoutReplacingInput)
{
    CommandRegistry registry;
    const auto snapshot = registry.Register(CompletionCommand("render.graph.snapshot"));
    const auto resource = registry.Register(CompletionCommand("render.graph.resource"));
    const auto screenshot = registry.Register(CompletionCommand("render.screenshot"));
    ASSERT_TRUE(snapshot.IsSuccess());
    ASSERT_TRUE(resource.IsSuccess());
    ASSERT_TRUE(screenshot.IsSuccess());
    CommandConsoleModel model(&registry);

    EXPECT_FALSE(model.HandleInput(ConsoleInputEvent::Edited, "render.graph.", 13));
    EXPECT_EQ(model.Completions(), (std::vector<std::string>{
        "render.graph.resource", "render.graph.snapshot"}));
    EXPECT_FALSE(model.HandleInput(ConsoleInputEvent::Edited, "render.graph.sn", 15));
    EXPECT_EQ(model.Completions(), (std::vector<std::string>{"render.graph.snapshot"}));
    const auto filled = model.HandleInput(ConsoleInputEvent::Complete, "render.graph.sn", 15);
    ASSERT_TRUE(filled);
    EXPECT_EQ(filled->text, "render.graph.snapshot");
}

TEST(CommandConsoleModelTest, ClickedSuggestionPreservesLeadingWhitespaceAndArguments)
{
    CommandRegistry registry;
    const auto registered = registry.Register(CompletionCommand("render.graph.snapshot"));
    ASSERT_TRUE(registered.IsSuccess());
    CommandConsoleModel model(&registry);
    const std::string text = "  render.graph.sn limit=4";
    EXPECT_FALSE(model.HandleInput(ConsoleInputEvent::Edited, text, 17));
    ASSERT_EQ(model.Completions(), (std::vector<std::string>{"render.graph.snapshot"}));

    const auto filled = model.ReplaceCurrentToken(text, model.Completions().front());
    EXPECT_EQ(filled.text, "  render.graph.snapshot limit=4");
    EXPECT_EQ(filled.cursor, std::string("  render.graph.snapshot").size());
    EXPECT_TRUE(model.Completions().empty());
}

TEST(CommandConsoleModelTest, ClearsStaleSuggestionsAndTracksProviderLifetimeOnEdits)
{
    CommandRegistry registry;
    CommandConsoleModel model(&registry);
    {
        const auto registered = registry.Register(CompletionCommand("render.screenshot"));
        ASSERT_TRUE(registered.IsSuccess());
        model.HandleInput(ConsoleInputEvent::Edited, "render.sc", 9);
        ASSERT_FALSE(model.Completions().empty());
        model.HandleInput(ConsoleInputEvent::Edited, "", 0);
        EXPECT_TRUE(model.Completions().empty());
        model.HandleInput(ConsoleInputEvent::Edited, "render.sc", 9);
        ASSERT_FALSE(model.Completions().empty());
        model.HandleInput(ConsoleInputEvent::Edited, "missing", 7);
        EXPECT_TRUE(model.Completions().empty());
    }
    model.HandleInput(ConsoleInputEvent::Edited, "render.sc", 9);
    EXPECT_TRUE(model.Completions().empty());
}

TEST(CommandConsoleModelTest, SuggestsSchemaValuesWhileTypingArguments)
{
    CommandRegistry registry;
    auto descriptor = CompletionCommand("render.screenshot");
    descriptor.schema.arguments.push_back(
        {"view", CommandValueType::Enum, false, {}, {"scene_color", "base_color"}});
    const auto registered = registry.Register(std::move(descriptor));
    ASSERT_TRUE(registered.IsSuccess());
    CommandConsoleModel model(&registry);
    const std::string text = "render.screenshot view=sc";
    EXPECT_FALSE(model.HandleInput(ConsoleInputEvent::Edited, text, text.size()));
    ASSERT_EQ(model.Completions(), (std::vector<std::string>{"view=scene_color"}));
    const auto filled = model.HandleInput(ConsoleInputEvent::Complete, text, text.size());
    ASSERT_TRUE(filled);
    EXPECT_EQ(filled->text, "render.screenshot view=scene_color");
}
