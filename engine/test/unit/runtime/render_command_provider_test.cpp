#include <gtest/gtest.h>

#include "render/command/render_command_provider.h"

namespace
{
    namespace command = kpengine::runtime::command;
    namespace render = kpengine::render;

    auto NoRenderSystem()
    {
        return []() -> render::RenderSystem * { return nullptr; };
    }

    render::RenderSettingsCommandSubmit SettingsSink()
    {
        return [](std::string_view, kpengine::settings::SettingValues,
                  const command::CommandContext &context, std::optional<render::PathTraceOutputProbe>)
        {
            return command::CommandResult{command::CommandStatus::Success, "accepted", context.request_id, {}};
        };
    }
}

TEST(RenderCommandProviderTest, OwnsCanonicalNamesAndReleasesRegistrations)
{
    command::CommandRegistry registry;
    {
        auto commands = render::RegisterRenderCommands(registry, NoRenderSystem(), SettingsSink());
        ASSERT_TRUE(commands.IsSuccess()) << commands.diagnostic;
        for (const char *name : {"render.path_tracing.probe", "render.path_tracing.configure",
                                "render.screen_space_ao.configure", "render.temporal_aa.configure",
                                "render.height_fog.configure", "render.path_tracing.debug.fail_next_dispatch"})
            EXPECT_TRUE(registry.Find(name)) << name;
        const auto unavailable = registry.Execute({"render.path_tracing.debug.fail_next_dispatch", {}},
            {command::CommandOrigin::Test, command::CommandThread::Game, command::CommandCapability::Mutating});
        EXPECT_EQ(unavailable.status, command::CommandStatus::Failed);
        EXPECT_FALSE(registry.Find("render.path_trace_probe"));
    }
    EXPECT_FALSE(registry.Find("render.path_tracing.probe"));
    EXPECT_FALSE(registry.Find("render.height_fog.configure"));
}

TEST(RenderCommandProviderTest, RollsBackPartialRegistrationOnCollision)
{
    command::CommandRegistry registry;
    const auto existing = registry.Register({"render.temporal_aa.configure", "OtherProvider", "",
        command::CommandCategory::Test, {}, {},
        [](const command::CommandCall &, const command::CommandContext &) { return command::CommandResult{}; }});
    ASSERT_TRUE(existing.IsSuccess());
    const auto commands = render::RegisterRenderCommands(registry, NoRenderSystem(), SettingsSink());
    EXPECT_FALSE(commands.IsSuccess());
    EXPECT_FALSE(registry.Find("render.path_tracing.probe"));
    EXPECT_FALSE(registry.Find("render.path_tracing.configure"));
    ASSERT_TRUE(registry.Find("render.temporal_aa.configure"));
    EXPECT_EQ(registry.Find("render.temporal_aa.configure")->provider, "OtherProvider");
}

TEST(RenderCommandProviderTest, HeightFogUsesTheInjectedSettingsSubmissionRoute)
{
    command::CommandRegistry registry;
    bool submitted = false;
    auto commands = render::RegisterRenderCommands(registry, NoRenderSystem(),
        [&](std::string_view section, kpengine::settings::SettingValues,
            const command::CommandContext &context, std::optional<render::PathTraceOutputProbe> probe)
        {
            EXPECT_EQ(section, "render.height_fog");
            EXPECT_FALSE(probe);
            submitted = true;
            return command::CommandResult{command::CommandStatus::Success, "accepted", context.request_id, {}};
        });
    ASSERT_TRUE(commands.IsSuccess());
    const auto result = registry.Execute({"render.height_fog.configure",
        {{"enabled", true}, {"affect_sky", false}, {"density", 0.01}, {"reference_height", 0.0},
         {"height_falloff", 0.1}, {"max_distance", 100.0}, {"red", 0.5}, {"green", 0.5}, {"blue", 0.5}}},
        {command::CommandOrigin::Test, command::CommandThread::Game, command::CommandCapability::Mutating});
    EXPECT_EQ(result.status, command::CommandStatus::Success) << result.message;
    EXPECT_TRUE(submitted);
}
