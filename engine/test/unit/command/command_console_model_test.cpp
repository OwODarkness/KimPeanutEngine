#include <gtest/gtest.h>

#include <utility>

#include "command/editor/command_console_model.h"

using namespace kpengine::runtime::command;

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
