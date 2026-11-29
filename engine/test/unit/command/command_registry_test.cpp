#include <gtest/gtest.h>

#include <array>
#include <utility>

#include "command/command_registry.h"
#include "command/command_registry.commands.h"
#include "command/command_name.h"

namespace
{
    using kpengine::runtime::command::CommandCall;
    using kpengine::runtime::command::CommandCategory;
    using kpengine::runtime::command::CommandContext;
    using kpengine::runtime::command::CommandOrigin;
    using kpengine::runtime::command::CommandRegistry;
    using kpengine::runtime::command::CommandResult;
    using kpengine::runtime::command::CommandStatus;
}

TEST(CommandRegistryTest, RejectsMalformedNamesAndUnreservedRootCommands)
{
    using namespace kpengine::runtime::command;
    CommandRegistry registry;
    for (const char *name : {"render..capture", "Render.capture", "cpu-stats",
                             "render._capture", "render.capture_", "render.capture__view",
                             "render.2d", ".capture", "render.", "play", ""})
    {
        auto registration = registry.Register({name, "TestProvider", "",
            CommandCategory::Test, {}, {},
            [](const CommandCall &, const CommandContext &) { return CommandResult{}; }});
        EXPECT_FALSE(registration.IsSuccess()) << name;
        EXPECT_EQ(registration.status, CommandRegistrationStatus::InvalidDescriptor) << name;
    }
    for (const char *name : {"help", "stats", "shutdown", "version", "render.path_tracing.configure"})
        EXPECT_TRUE(IsCanonicalCommandName(name)) << name;
}

TEST(CommandRegistryTest, RegistersFindsExecutesAndUnregisters)
{
    CommandRegistry registry;
    int execution_count = 0;
    const auto registration = registry.Register({
        "test.echo",
        "TestCommandProvider",
        "Return a test result",
        CommandCategory::Test,
        {},
        {},
        [&execution_count](const CommandCall &call, const CommandContext &context)
        {
            ++execution_count;
            EXPECT_EQ(call.name, "test.echo");
            EXPECT_EQ(context.origin, CommandOrigin::Test);
            return CommandResult{CommandStatus::Success, "ok", 0, {}};
        },
    });

    ASSERT_TRUE(registration.IsSuccess());
    EXPECT_EQ(registration.registration.IsValid(), true);
    ASSERT_TRUE(registry.Find("test.echo").has_value());
    const CommandResult result = registry.Execute({"test.echo", {}}, {CommandOrigin::Test, {}});
    EXPECT_TRUE(result.IsSuccess());
    EXPECT_EQ(execution_count, 1);

    // Registration is owned by the scoped token and is removed at scope exit.
}

TEST(CommandRegistryTest, RegistrationTokenControlsLifetime)
{
    CommandRegistry registry;
    {
        const auto registration = registry.Register({
            "test.scoped",
            "TestCommandProvider",
            "",
            CommandCategory::Test,
            {},
            {},
            [](const CommandCall &, const CommandContext &)
            { return CommandResult{CommandStatus::Success, {}, 0, {}}; },
        });
        ASSERT_TRUE(registration.IsSuccess());
        EXPECT_TRUE(registry.Find("test.scoped").has_value());
    }

    EXPECT_FALSE(registry.Find("test.scoped").has_value());
    EXPECT_EQ(registry.Execute({"test.scoped", {}}, {}).status, CommandStatus::NotFound);
}

TEST(CommandRegistryTest, RegistrationTokenMovesOwnership)
{
    CommandRegistry registry;
    auto first = registry.Register({
        "test.move", "TestProvider", "", CommandCategory::Test, {}, {},
        [](const CommandCall &, const CommandContext &)
        { return CommandResult{CommandStatus::Success, {}, 0, {}}; },
    });
    ASSERT_TRUE(first.IsSuccess());

    auto second = std::move(first.registration);
    EXPECT_FALSE(first.registration.IsValid());
    EXPECT_TRUE(second.IsValid());
    EXPECT_TRUE(registry.Find("test.move").has_value());
}

TEST(CommandRegistryTest, RejectsMalformedAndDuplicateRegistrations)
{
    CommandRegistry registry;
    EXPECT_EQ(registry.Register({}).status,
              kpengine::runtime::command::CommandRegistrationStatus::InvalidDescriptor);

    const auto first = registry.Register({
        "test.duplicate",
        "FirstProvider",
        "",
        CommandCategory::Test,
        {},
        {},
        [](const CommandCall &, const CommandContext &)
        { return CommandResult{CommandStatus::Success, {}, 0, {}}; },
    });
    ASSERT_TRUE(first.IsSuccess());
    const auto duplicate = registry.Register({
        "test.duplicate",
        "SecondProvider",
        "",
        CommandCategory::Test,
        {},
        {},
        [](const CommandCall &, const CommandContext &)
        { return CommandResult{CommandStatus::Success, {}, 0, {}}; },
    });
    EXPECT_EQ(duplicate.status,
              kpengine::runtime::command::CommandRegistrationStatus::DuplicateName);
    EXPECT_NE(duplicate.diagnostic.find("FirstProvider"), std::string::npos);
}

TEST(CommandRegistryTest, ListsCommandsDeterministically)
{
    CommandRegistry registry;
    const auto first = registry.Register({
        "test.zeta", "TestProvider", "", CommandCategory::Test, {}, {},
        [](const CommandCall &, const CommandContext &)
        { return CommandResult{CommandStatus::Success, {}, 0, {}}; },
    });
    const auto second = registry.Register({
        "test.alpha", "TestProvider", "", CommandCategory::Test, {}, {},
        [](const CommandCall &, const CommandContext &)
        { return CommandResult{CommandStatus::Success, {}, 0, {}}; },
    });
    ASSERT_TRUE(first.IsSuccess());
    ASSERT_TRUE(second.IsSuccess());

    const auto commands = registry.List();
    ASSERT_EQ(commands.size(), 4U);
    EXPECT_EQ(commands[0].name, "commands.list");
    EXPECT_EQ(commands[1].name, "help");
    EXPECT_EQ(commands[2].name, "test.alpha");
    EXPECT_EQ(commands[3].name, "test.zeta");
}

TEST(CommandRegistryTest, BuiltinHelpAndListCommandsAreStructured)
{
    CommandRegistry registry;
    const auto registration = registry.Register({
        "test.help_target", "TestProvider", "Target help", CommandCategory::Test, {}, {},
        [](const CommandCall &, const CommandContext &)
        { return CommandResult{CommandStatus::Success, {}, 0, {}}; },
    });
    ASSERT_TRUE(registration.IsSuccess());

    const CommandResult list = registry.Execute({"commands.list", {}}, {});
    ASSERT_TRUE(list.IsSuccess());
    EXPECT_NE(list.message.find("test.help_target"), std::string::npos);
    EXPECT_TRUE(std::holds_alternative<uint64_t>(list.data.at("count")));

    const CommandResult help = registry.Execute(
        {"help", {{"name", std::string{"test.help_target"}}}}, {});
    ASSERT_TRUE(help.IsSuccess());
    EXPECT_NE(help.message.find("Target help"), std::string::npos);
    EXPECT_NE(help.message.find("Usage: test.help_target"), std::string::npos);
    EXPECT_EQ(std::get<std::string>(help.data.at("provider")), "TestProvider");
}

TEST(CommandRegistryTest, BuiltinsMatchGeneratedCommandMetadata)
{
    namespace specs = kpengine::runtime::command::generated::engine_runtime_command_command_registry_commands;
    const std::array expected{
        specs::Bind_CommandsList({}),
        specs::Bind_Help({}),
    };
    CommandRegistry registry;
    for (const auto &declared : expected)
    {
        const auto registered = registry.Find(declared.name);
        ASSERT_TRUE(registered.has_value());
        EXPECT_EQ(registered->provider, declared.provider);
        EXPECT_EQ(registered->help, declared.help);
        EXPECT_EQ(registered->category, declared.category);
        EXPECT_EQ(registered->flags, declared.flags);
        EXPECT_EQ(registered->execution_thread, declared.execution_thread);
        ASSERT_EQ(registered->schema.arguments.size(), declared.schema.arguments.size());
        for (size_t index = 0; index < declared.schema.arguments.size(); ++index)
        {
            EXPECT_EQ(registered->schema.arguments[index].name,
                      declared.schema.arguments[index].name);
            EXPECT_EQ(registered->schema.arguments[index].type,
                      declared.schema.arguments[index].type);
            EXPECT_EQ(registered->schema.arguments[index].required,
                      declared.schema.arguments[index].required);
            EXPECT_EQ(registered->schema.arguments[index].enum_values,
                      declared.schema.arguments[index].enum_values);
        }
    }
}

TEST(CommandRegistryTest, ShutdownClearsCommandsAndRejectsFutureWork)
{
    CommandRegistry registry;
    const auto registration = registry.Register({
        "test.shutdown", "TestProvider", "", CommandCategory::Test, {}, {},
        [](const CommandCall &, const CommandContext &)
        { return CommandResult{CommandStatus::Pending, "pending", 17, {}}; },
    });
    ASSERT_TRUE(registration.IsSuccess());

    registry.Shutdown();
    EXPECT_TRUE(registry.IsShutdown());
    EXPECT_FALSE(registry.Find("test.shutdown").has_value());
    EXPECT_EQ(registry.Execute({"test.shutdown", {}}, {}).status, CommandStatus::Shutdown);
    EXPECT_EQ(registry.Register({
                  "test.after_shutdown", "TestProvider", "", CommandCategory::Test, {}, {},
                  [](const CommandCall &, const CommandContext &)
                  { return CommandResult{CommandStatus::Success, {}, 0, {}}; },
              }).status,
              kpengine::runtime::command::CommandRegistrationStatus::Shutdown);
}
