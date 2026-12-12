#include <gtest/gtest.h>

#include "render/command/render_command_provider.h"
#include "render/render_system.h"
#include "render/command/render_graph_command_provider.h"

TEST(RenderGraphCommandProviderTest, RegistersReadOnlyImmediateCommandsAndReleasesTheirLifetime)
{
    using namespace kpengine;
    runtime::command::CommandRegistry registry;
    {
        auto commands = render::RegisterRenderGraphCommands(registry, [] {
            return std::shared_ptr<const render::RenderGraphObservationFrame>{};
        });
        ASSERT_TRUE(commands.succeeded) << commands.diagnostic;
        for (const char *name : {"render.graph.snapshot", "render.graph.pass", "render.graph.resource",
                                "render.graph.explain", "render.graph.diff", "render.graph.capabilities"})
        {
            const auto descriptor = registry.Find(name);
            ASSERT_TRUE(descriptor);
            EXPECT_EQ(descriptor->execution_thread, runtime::command::CommandThread::Immediate);
            EXPECT_FALSE(runtime::command::HasCommandFlag(descriptor->flags, runtime::command::CommandFlags::MutatesState));
        }
        const auto capabilities = registry.Execute({"render.graph.capabilities", {}},
            {runtime::command::CommandOrigin::Test, runtime::command::CommandThread::Immediate});
        ASSERT_TRUE(capabilities.IsSuccess());
        EXPECT_TRUE(capabilities.structured_json.contains("graph"));
        const auto unavailable = registry.Execute({"render.graph.snapshot", {}},
            {runtime::command::CommandOrigin::Test, runtime::command::CommandThread::Immediate});
        EXPECT_EQ(unavailable.message, "observation_unavailable");
    }
    EXPECT_FALSE(registry.Find("render.graph.snapshot"));
}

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
                                "render.height_fog.configure", "render.path_tracing.debug.fail_next_dispatch",
                                "render.geometry.view", "render.geometry.compute_fixture", "render.geometry.cluster",
                                "render.lab.describe", "render.lab.freeze", "render.lab.run",
                                "render.lab.report", "render.lab.release", "render.lab.measure_gi"})
            EXPECT_TRUE(registry.Find(name)) << name;
        const auto unavailable = registry.Execute({"render.path_tracing.debug.fail_next_dispatch", {}},
            {command::CommandOrigin::Test, command::CommandThread::Game, command::CommandCapability::Mutating});
        EXPECT_EQ(unavailable.status, command::CommandStatus::Failed);
        EXPECT_FALSE(registry.Find("render.path_trace_probe"));
    }
    EXPECT_FALSE(registry.Find("render.path_tracing.probe"));
    EXPECT_FALSE(registry.Find("render.height_fog.configure"));
    EXPECT_FALSE(registry.Find("render.geometry.cluster"));
    EXPECT_FALSE(registry.Find("render.lab.run"));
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

TEST(RenderCommandProviderTest, GeometryViewQueriesStateAndRejectsUnavailableOrInvalidModes)
{
    command::CommandRegistry registry;
    render::RenderSystem system;
    auto commands = render::RegisterRenderCommands(registry, [&] { return &system; }, SettingsSink());
    ASSERT_TRUE(commands.IsSuccess());
    const command::CommandContext context{command::CommandOrigin::Test,
        command::CommandThread::Game, command::CommandCapability::Mutating};
    const auto query = registry.Execute({"render.geometry.view", {}}, context);
    EXPECT_EQ(query.status, command::CommandStatus::Success);
    EXPECT_EQ(system.GetGeometryDiagnosticInfo().requested, render::GeometryDiagnosticView::Lit);
    const auto triangles = registry.Execute({"render.geometry.view", {{"mode", std::string("triangles")}}}, context);
    EXPECT_EQ(triangles.status, command::CommandStatus::Failed);
    const auto invalid = registry.Execute({"render.geometry.view", {{"mode", std::string("clusters")}}}, context);
    EXPECT_NE(invalid.status, command::CommandStatus::Success);
    const auto lit = registry.Execute({"render.geometry.view", {{"mode", std::string("lit")}}}, context);
    EXPECT_EQ(lit.status, command::CommandStatus::Success);
}

TEST(RenderCommandProviderTest, ComputeFixtureQueriesAndCoalescesAnUnstartedRequest)
{
    command::CommandRegistry registry;
    render::RenderSystem system;
    auto commands = render::RegisterRenderCommands(registry, [&] { return &system; }, SettingsSink());
    ASSERT_TRUE(commands.IsSuccess());
    const command::CommandContext context{command::CommandOrigin::Test,
        command::CommandThread::Game, command::CommandCapability::Mutating};
    EXPECT_EQ(registry.Execute({"render.geometry.compute_fixture", {}}, context).status, command::CommandStatus::Success);
    EXPECT_EQ(system.GetComputeIndirectFixtureStatus().state, "idle");
    EXPECT_EQ(registry.Execute({"render.geometry.compute_fixture", {{"mode", std::string("normal")}}}, context).status,
        command::CommandStatus::Success);
    EXPECT_EQ(system.GetComputeIndirectFixtureStatus().state, "queued");
    EXPECT_EQ(registry.Execute({"render.geometry.compute_fixture", {{"mode", std::string("empty")}}}, context).status,
        command::CommandStatus::Failed);
    EXPECT_NE(registry.Execute({"render.geometry.compute_fixture", {{"mode", std::string("invalid")}}}, context).status,
        command::CommandStatus::Success);
    EXPECT_FALSE(system.HasSceneRenderer());
}


TEST(RenderCommandProviderTest, ClusterReferenceDefaultsToSourceAndRejectsOverBudgetMutation)
{
    command::CommandRegistry registry;
    render::RenderSystem system;
    auto commands = render::RegisterRenderCommands(registry, [&] { return &system; }, SettingsSink());
    ASSERT_TRUE(commands.IsSuccess());
    const command::CommandContext context{command::CommandOrigin::Test,
        command::CommandThread::Game, command::CommandCapability::Mutating};
    EXPECT_TRUE(registry.Execute({"render.geometry.cluster", {}}, context).IsSuccess());
    EXPECT_EQ(system.GetClusterReferenceSettings().mode, render::ClusterReferenceSettings::Mode::Source);
    EXPECT_TRUE(registry.Execute({"render.geometry.cluster", {{"mode", std::string("bvh")}, {"threshold", 1.0}}}, context).IsSuccess());
    const auto revision = system.GetClusterReferenceSettings().revision;
    EXPECT_FALSE(registry.Execute({"render.geometry.cluster", {{"mode", std::string("full")}, {"resident_mib", uint64_t{513}}}}, context).IsSuccess());
    EXPECT_EQ(system.GetClusterReferenceSettings().revision, revision);
    EXPECT_EQ(system.GetClusterReferenceSettings().mode, render::ClusterReferenceSettings::Mode::Bvh);
}

TEST(RenderCommandProviderTest, ShaderLabRequiresSceneForMutation)
{
    command::CommandRegistry registry;
    render::RenderSystem system;
    auto commands = render::RegisterRenderCommands(registry, [&] { return &system; }, SettingsSink());
    ASSERT_TRUE(commands.IsSuccess()) << commands.diagnostic;
    const command::CommandContext ctx{command::CommandOrigin::Test,
        command::CommandThread::Game, command::CommandCapability::Mutating};
    const auto description = registry.Execute({"render.lab.describe", {}}, ctx);
    ASSERT_TRUE(description.IsSuccess());
    EXPECT_NE(description.structured_json.at("lab").find("gi.compose.confidence"), std::string::npos);
    EXPECT_EQ(registry.Execute({"render.lab.freeze", {{"selection", std::string("old")}}}, ctx).message,
              "scene_unavailable");
    EXPECT_EQ(registry.Execute({"render.lab.run", {{"fixture", uint64_t{1}}}}, ctx).message, "scene_unavailable");
    EXPECT_EQ(registry.Execute({"render.lab.report", {}}, ctx).message, "unknown_experiment");
    EXPECT_FALSE(registry.Execute({"render.lab.run", {{"case_id", std::string("invalid")}}}, ctx).IsSuccess());
    EXPECT_FALSE(system.HasSceneRenderer());
}

TEST(RenderCommandProviderTest, ShaderLabRejectsAmbiguityAndQueuesOneExperiment)
{
    render::ShaderLab lab;
    const auto call = [&](std::string_view op, std::string_view args, std::string_view expected)
    {
        const auto response = lab.Execute(op, args, nullptr);
        EXPECT_NE(response.find(expected), std::string::npos) << response;
    };
    call("freeze", R"({"selection":"old"})", "stale_selection");
    call("freeze", R"({"selection":"old","case_id":"gi.compose.confidence"})", "invalid_case");
    call("run", R"({"fixture":1})", "stale_fixture");
    call("run", R"({"case_id":"gi.compose.confidence","candidate":"ao.radius1"})", "invalid_case");
    call("run", R"({"case_id":"gi.compose.confidence"})", "queued");
    call("run", R"({"case_id":"gi.compose.confidence"})", "busy");
    call("report", R"({"experiment":1})", "queued");
    call("release", R"({"experiment":2})", "busy");
    call("release", R"({"experiment":1,"fixture":1})", "ambiguous_release");
    call("release", R"({"experiment":1})", "cancelling");
}

TEST(RenderCommandProviderTest, ShaderLabObserversKeepImmutableProgressAcrossCancellation)
{
    render::ShaderLab lab;
    EXPECT_FALSE(lab.GetProgress().busy);
    lab.Execute("run", R"({"case_id":"gi.compose.confidence","initiator":"agent"})", nullptr);
    const auto queued = lab.GetProgress();
    ASSERT_TRUE(queued.busy);
    EXPECT_EQ(queued.step, 1u);
    EXPECT_EQ(queued.steps, 3u);
    ASSERT_TRUE(queued.history);
    ASSERT_EQ(queued.history->size(), 1u);
    EXPECT_EQ(queued.history->back().initiator, "agent");
    EXPECT_EQ(queued.history->back().case_id, "gi.compose.confidence");
    lab.Execute("report", "{}", nullptr);
    EXPECT_EQ(lab.GetProgress().revision, queued.revision);
    EXPECT_EQ(lab.GetProgress().history, queued.history);
    lab.Execute("release", R"({"experiment":1})", nullptr);
    const auto cancelled = lab.GetProgress();
    EXPECT_GT(cancelled.revision, queued.revision);
    EXPECT_EQ(cancelled.phase, "cancelling");
    EXPECT_EQ(queued.history->back().state, "queued");
}
