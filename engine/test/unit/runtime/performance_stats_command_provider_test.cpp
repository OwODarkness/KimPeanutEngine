#include "render/render_graph/render_graph_observation.h"
#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <variant>

#include "command/command_registry.h"
#include "stats/performance_stats_command_provider.h"

namespace kpengine::runtime
{
    TEST(PerformanceStatsCommandProviderTest, DiscoversNewGraphPassInCpuGpuAndCombinedExports)
    {
        render::RenderGraphBuilder graph;
        graph.AddPass({"SyntheticNewPass", render::RenderGraphPassCondition::Always, true, true});
        const auto plan = graph.Compile();
        ASSERT_TRUE(plan.Succeeded());
        auto frame = std::make_shared<render::RenderGraphObservationFrame>();
        frame->catalog = plan.graph->ObservationCatalog();
        frame->cpu_frame = 91;
        frame->passes.resize(1);
        frame->passes[0].cpu_time_ms = 1.5;
        frame->passes[0].gpu_time_ms = 2.0;
        frame->passes[0].outcome = render::RenderGraphPassOutcome::Executed;
        PerformanceStatsSnapshot snapshot;
        snapshot.profile.graph = frame;
        snapshot.profile.summary.graph_gpu_frames = 128;
        render::RenderGraphPassSummary sample_count;
        sample_count.instance_id = frame->catalog->passes[0].instance_id;
        sample_count.gpu_samples = 127;
        snapshot.profile.summary.graph_passes.push_back(sample_count);
        command::CommandRegistry registry;
        const auto registration = RegisterPerformanceStatsCommands(registry, [snapshot] { return snapshot; });
        ASSERT_TRUE(registration.IsSuccess());
        for (const char *name : {"stats.cpu", "stats.gpu", "stats"})
        {
            const auto result = registry.Execute({name, {}},
                {command::CommandOrigin::Test, command::CommandThread::Game});
            ASSERT_TRUE(result.IsSuccess()) << name;
            ASSERT_TRUE(result.data.contains("pass.synthetic_new.cpu_ms")) << name;
            EXPECT_DOUBLE_EQ(std::get<double>(result.data.at("pass.synthetic_new.cpu_ms")), 1.5);
            EXPECT_EQ(std::get<uint64_t>(result.data.at("summary_graph_gpu_frames")), 128);
            if (std::string_view(name) != "stats.cpu")
            {
                EXPECT_EQ(std::get<uint64_t>(result.data.at("pass.synthetic_new.gpu_samples")), 127);
                EXPECT_DOUBLE_EQ(std::get<double>(result.data.at("total_gpu_ms")), 2.0);
            }
        }
    }

    namespace
    {
        const command::CommandValue *Find(const command::CommandData &data, const char *name)
        {
            const auto iterator = data.find(name);
            return iterator == data.end() ? nullptr : &iterator->second;
        }
    }

    TEST(PerformanceStatsCommandProviderTest, ReportsProcessGpuMemoryAndKeepsMissingValuesNull)
    {
        PerformanceStatsSnapshot snapshot;
        snapshot.profile.frame_number = 1;
        snapshot.gpu_usage_percent = 37.5F;
        snapshot.gpu_stats = {37.5F, uint64_t{768} * 1024 * 1024, uint64_t{4} * 1024 * 1024 * 1024, 7};
        command::CommandRegistry registry;
        const auto registration = RegisterPerformanceStatsCommands(registry, [&snapshot] { return snapshot; });
        ASSERT_TRUE(registration.IsSuccess());
        auto result = registry.Execute({"stats.gpu", {}}, {command::CommandOrigin::Test, command::CommandThread::Game});
        ASSERT_TRUE(result.IsSuccess());
        EXPECT_EQ(std::get<uint64_t>(result.data.at("gpu_local_memory_usage_bytes")), uint64_t{768} * 1024 * 1024);
        EXPECT_EQ(std::get<std::string>(result.data.at("gpu_usage_scope")), "process_busiest_engine");
        EXPECT_EQ(std::get<uint64_t>(result.data.at("gpu_telemetry_sample")), 7);
        snapshot.gpu_stats = {}; snapshot.gpu_usage_percent.reset();
        result = registry.Execute({"stats.gpu", {}}, {command::CommandOrigin::Test, command::CommandThread::Game});
        ASSERT_TRUE(result.IsSuccess());
        EXPECT_TRUE(std::holds_alternative<std::monostate>(result.data.at("gpu_local_memory_usage_bytes")));
        EXPECT_TRUE(std::holds_alternative<std::monostate>(result.data.at("gpu_usage_percent")));
    }

    TEST(PerformanceStatsCommandProviderTest, RegistersThreeCommandsAndSupportsJsonFlag)
    {
        PerformanceStatsSnapshot expected{};
        expected.profile.frame_number = 42;
        expected.profile.graphics_api = GraphicsAPIType::GRAPHICS_API_VULKAN;
        expected.profile.path_tracing_available = true;
        expected.profile.path_trace_active = true;
        expected.profile.draw_calls = 7;
        expected.profile.passes[static_cast<size_t>(render::RenderProfilePass::GBuffer)]
            .gpu_time_ms = 1.25;
        expected.profile.passes[static_cast<size_t>(render::RenderProfilePass::GBuffer)]
            .cpu_time_ms = 0.75;
        expected.profile.graph_pass_outcomes[
            static_cast<size_t>(render::RenderProfilePass::GBuffer)] =
            render::RenderGraphPassOutcome::Executed;
        expected.profile.last_required_graph_failure.valid = true;
        expected.profile.last_required_graph_failure.frame_number = 41;
        expected.profile.last_required_graph_failure.path_trace_samples = 128;
        expected.profile.last_required_graph_failure.pass_outcomes[
            static_cast<size_t>(render::RenderProfilePass::RayTracingPathTrace)] =
            render::RenderGraphPassOutcome::Failed;
        expected.profile.last_required_graph_failure.pass_outcomes[
            static_cast<size_t>(render::RenderProfilePass::RayTracingToneMap)] =
            render::RenderGraphPassOutcome::SkippedDependency;
        expected.profile.ray_tracing_build_diagnostic_count = 1;
        auto &build_diagnostic = expected.profile.ray_tracing_build_diagnostics[0];
        build_diagnostic.sequence = 7;
        build_diagnostic.frame_number = 42;
        build_diagnostic.token = 11;
        build_diagnostic.submission_serial = 19;
        build_diagnostic.completed_serial = 19;
        build_diagnostic.physical_resource_signature = 0x1234;
        build_diagnostic.target_id = 3;
        build_diagnostic.target_generation = 2;
        build_diagnostic.build_count = 4;
        build_diagnostic.recorded_build_count = 4;
        build_diagnostic.geometry_count = 4;
        build_diagnostic.geometry_buffer_count = 8;
        build_diagnostic.scratch_buffer_count = 4;
        build_diagnostic.type = graphics::RayTracingAccelerationStructureType::BottomLevel;
        build_diagnostic.mode = graphics::RayTracingBuildMode::Build;
        build_diagnostic.stage = graphics::RayTracingBuildDiagnosticStage::Retired;
        expected.profile.summary.passes[static_cast<size_t>(render::RenderProfilePass::GBuffer)]
            .gpu_p95_ms = 2.5;
        expected.frame_loop.frame_total_ms = 16.6;

        command::CommandRegistry registry;
        const auto registration = RegisterPerformanceStatsCommands(
            registry, [expected] { return expected; });
        ASSERT_TRUE(registration.IsSuccess()) << registration.diagnostic;

        const auto descriptors = registry.List();
        const auto is_stats_command = [](const command::CommandDesc &descriptor)
        {
            return descriptor.name == "stats.gpu" || descriptor.name == "stats.cpu" ||
                   descriptor.name == "stats";
        };
        EXPECT_EQ(std::count_if(descriptors.begin(), descriptors.end(), is_stats_command), 3);

        std::optional<command::CommandResult> completed;
        const command::CommandResult pending = registry.ExecuteText(
            "stats.gpu --json",
            {command::CommandOrigin::Test, command::CommandThread::Immediate},
            [&completed](const command::CommandResult &result) { completed = result; });
        ASSERT_EQ(pending.status, command::CommandStatus::Pending) << pending.message;
        ASSERT_EQ(registry.PumpGameThread(), 1U);
        ASSERT_TRUE(completed.has_value());
        EXPECT_EQ(completed->status, command::CommandStatus::Success);
        ASSERT_NE(Find(completed->data, "format"), nullptr);
        EXPECT_EQ(std::get<std::string>(*Find(completed->data, "format")), "json");
        ASSERT_NE(Find(completed->data, "frame_number"), nullptr);
        EXPECT_EQ(std::get<uint64_t>(*Find(completed->data, "frame_number")), 42U);
        ASSERT_NE(Find(completed->data, "path_tracing_available"), nullptr);
        EXPECT_TRUE(std::get<bool>(*Find(completed->data, "path_tracing_available")));
        ASSERT_NE(Find(completed->data, "path_trace_active"), nullptr);
        EXPECT_TRUE(std::get<bool>(*Find(completed->data, "path_trace_active")));
        ASSERT_NE(Find(completed->data, "g_buffer_ms"), nullptr);
        EXPECT_DOUBLE_EQ(std::get<double>(*Find(completed->data, "g_buffer_ms")), 1.25);
        ASSERT_NE(Find(completed->data, "pass.g_buffer.gpu_p95_ms"), nullptr);
        EXPECT_DOUBLE_EQ(std::get<double>(*Find(completed->data, "pass.g_buffer.gpu_p95_ms")), 2.5);
        ASSERT_NE(Find(completed->data, "pass.g_buffer.outcome"), nullptr);
        EXPECT_EQ(std::get<std::string>(*Find(completed->data, "pass.g_buffer.outcome")),
                  "executed");
        ASSERT_NE(Find(completed->data, "last_required_graph_failure.valid"), nullptr);
        EXPECT_TRUE(std::get<bool>(
            *Find(completed->data, "last_required_graph_failure.valid")));
        EXPECT_EQ(std::get<uint64_t>(
                      *Find(completed->data, "last_required_graph_failure.frame_number")),
                  41U);
        EXPECT_EQ(std::get<uint64_t>(*Find(
                      completed->data,
                      "last_required_graph_failure.path_trace_samples")),
                  128U);
        EXPECT_EQ(std::get<std::string>(*Find(
                      completed->data,
                      "last_required_graph_failure.pass.ray_tracing_path_trace")),
                  "failed");
        EXPECT_EQ(std::get<std::string>(*Find(
                      completed->data,
                      "last_required_graph_failure.pass.ray_tracing_tone_map")),
                  "skipped_dependency");
        ASSERT_NE(Find(completed->data, "ray_tracing_build_diagnostic_count"), nullptr);
        EXPECT_EQ(std::get<uint64_t>(
                      *Find(completed->data, "ray_tracing_build_diagnostic_count")),
                  1U);
        ASSERT_NE(Find(completed->data, "ray_tracing_build.0.stage"), nullptr);
        EXPECT_EQ(std::get<std::string>(*Find(completed->data, "ray_tracing_build.0.stage")),
                  "retired");
        EXPECT_EQ(std::get<uint64_t>(
                      *Find(completed->data, "ray_tracing_build.0.frame_number")),
                  42U);
        EXPECT_EQ(std::get<uint64_t>(
                      *Find(completed->data, "ray_tracing_build.0.recorded_build_count")),
                  4U);
        EXPECT_EQ(std::get<uint64_t>(
                      *Find(completed->data, "ray_tracing_build.0.physical_resource_signature")),
                  0x1234U);

        std::optional<command::CommandResult> combined;
        const command::CommandResult combined_pending = registry.ExecuteText(
            "stats --json",
            {command::CommandOrigin::Test, command::CommandThread::Immediate},
            [&combined](const command::CommandResult &result) { combined = result; });
        ASSERT_EQ(combined_pending.status, command::CommandStatus::Pending)
            << combined_pending.message;
        ASSERT_EQ(registry.PumpGameThread(), 1U);
        ASSERT_TRUE(combined.has_value());
        ASSERT_NE(Find(combined->data, "pass.g_buffer.cpu_ms"), nullptr);
        EXPECT_DOUBLE_EQ(std::get<double>(*Find(combined->data, "pass.g_buffer.cpu_ms")), 0.75);
    }

    // The profiler reports no window log, so every stats command has to carry
    // enough state for a caller to know whether the percentiles mean anything.
    TEST(PerformanceStatsCommandProviderTest, ReportsProfileWindowStateAndTextureCosts)
    {
        PerformanceStatsSnapshot expected{};
        expected.profile.summary.complete = true;
        expected.profile.summary.warmup_frames_completed = 120;
        expected.profile.summary.samples_collected = 300;
        expected.profile.summary.cpu_total_p50_ms = 4.5;
        expected.profile.summary.cpu_present_p50_ms = 1.5;
        expected.profile.graph_compile_ms = 0.25;
        expected.profile.textures.dependency_count = 3;
        expected.profile.textures.resident_bytes = 2048;

        command::CommandRegistry registry;
        const auto registration = RegisterPerformanceStatsCommands(
            registry, [expected] { return expected; });
        ASSERT_TRUE(registration.IsSuccess()) << registration.diagnostic;

        std::optional<command::CommandResult> completed;
        const auto run = [&registry, &completed](const char *text)
        {
            completed.reset();
            const command::CommandResult pending = registry.ExecuteText(
                text, {command::CommandOrigin::Test, command::CommandThread::Immediate},
                [&completed](const command::CommandResult &result) { completed = result; });
            EXPECT_EQ(pending.status, command::CommandStatus::Pending) << pending.message;
            EXPECT_EQ(registry.PumpGameThread(), 1U);
            EXPECT_TRUE(completed.has_value());
        };

        run("stats.gpu --json");
        ASSERT_TRUE(completed.has_value());
        ASSERT_NE(Find(completed->data, "path_tracing_available"), nullptr);
        EXPECT_FALSE(std::get<bool>(*Find(completed->data, "path_tracing_available")));
        ASSERT_NE(Find(completed->data, "path_trace_active"), nullptr);
        EXPECT_FALSE(std::get<bool>(*Find(completed->data, "path_trace_active")));
        ASSERT_NE(Find(completed->data, "summary_complete"), nullptr);
        EXPECT_TRUE(std::get<bool>(*Find(completed->data, "summary_complete")));
        ASSERT_NE(Find(completed->data, "summary_warmup_frames_completed"), nullptr);
        EXPECT_EQ(std::get<uint64_t>(*Find(completed->data, "summary_warmup_frames_completed")),
                  120U);
        ASSERT_NE(Find(completed->data, "summary_samples_collected"), nullptr);
        EXPECT_EQ(std::get<uint64_t>(*Find(completed->data, "summary_samples_collected")), 300U);
        ASSERT_NE(Find(completed->data, "textures_dependency_count"), nullptr);
        EXPECT_EQ(std::get<uint64_t>(*Find(completed->data, "textures_dependency_count")), 3U);
        ASSERT_NE(Find(completed->data, "textures_resident_bytes"), nullptr);
        EXPECT_EQ(std::get<uint64_t>(*Find(completed->data, "textures_resident_bytes")), 2048U);

        run("stats.cpu --json");
        ASSERT_TRUE(completed.has_value());
        ASSERT_NE(Find(completed->data, "summary_complete"), nullptr);
        EXPECT_TRUE(std::get<bool>(*Find(completed->data, "summary_complete")));
        ASSERT_NE(Find(completed->data, "graph_compile_ms"), nullptr);
        EXPECT_DOUBLE_EQ(std::get<double>(*Find(completed->data, "graph_compile_ms")), 0.25);
        ASSERT_NE(Find(completed->data, "summary_cpu_total_p50_ms"), nullptr);
        EXPECT_DOUBLE_EQ(std::get<double>(*Find(completed->data, "summary_cpu_total_p50_ms")),
                         4.5);
        ASSERT_NE(Find(completed->data, "summary_cpu_present_p50_ms"), nullptr);
        EXPECT_DOUBLE_EQ(std::get<double>(*Find(completed->data, "summary_cpu_present_p50_ms")),
                         1.5);
    }
}
