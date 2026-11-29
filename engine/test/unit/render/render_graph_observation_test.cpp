#include <gtest/gtest.h>
#include <limits>
#include <nlohmann/json.hpp>

#include "render/render_graph/render_graph_executor.h"
#include "render/render_graph/render_graph_inspection.h"
#include "render/renderer_frame_targets.h"
#include "../../support/fake_render_backend.h"

namespace
{
    using namespace kpengine::render;
    namespace graphics = kpengine::graphics;
    using Json = nlohmann::json;

    CompiledRenderGraph MakePlan(bool second = true, bool enabled = true, bool reverse = false)
    {
        RenderGraphBuilder graph;
        const auto add = [&](std::string id, bool active, bool root) {
            RenderGraphPassDesc desc{"SyntheticPass", RenderGraphPassCondition::Optional, active, root};
            desc.observation.instance_id = std::move(id);
            desc.observation.type_id = "synthetic";
            graph.AddPass(std::move(desc));
        };
        if (reverse && second) add("synthetic/second", enabled, true);
        add("synthetic/first", true, true);
        if (!reverse && second) add("synthetic/second", enabled, true);
        add("synthetic/unused", true, false);
        auto result = graph.Compile();
        EXPECT_TRUE(result.Succeeded());
        return std::move(*result.graph);
    }

    RenderGraphObservationFrame Observe(const CompiledRenderGraph &plan, uint64_t frame = 10)
    {
        auto probe = std::make_shared<kpengine::test::BackendProbe>();
        kpengine::test::FakeBackend backend(probe);
        RenderGraphBindings bindings;
        RenderGraphExecutor executor;
        EXPECT_TRUE(executor.BeginFrame(plan, bindings, *backend.GetCommandRecorder(), nullptr, frame));
        EXPECT_TRUE(executor.ExecuteRenderer({}, [](const RenderGraphPassContext &context) {
            context.GetRecorder().DrawIndexed(12, 3);
            return true;
        }));
        EXPECT_TRUE(executor.Finalize().Succeeded());
        return executor.GetObservation();
    }

    void Pending(RenderGraphObservationFrame &frame)
    {
        frame.gpu_coverage = "pending";
        for (auto &pass : frame.passes)
            if (pass.outcome == RenderGraphPassOutcome::Executed) pass.gpu_availability = "pending";
    }
}

TEST(RenderGraphObservation, ExtendsInstancesAndTracksReorderDisableCullAndRemoval)
{
    const auto plan = MakePlan();
    const auto original = Observe(plan);
    ASSERT_EQ(original.catalog->passes.size(), 3U);
    for (const char *id : {"synthetic/first", "synthetic/second"})
    {
        const auto *pass = FindGraphPass(original, id);
        ASSERT_NE(pass, nullptr);
        EXPECT_TRUE(pass->cpu_time_ms.has_value());
        EXPECT_TRUE(pass->work_available);
        EXPECT_EQ(pass->work.draw_calls_emitted, 1U);
        EXPECT_EQ(pass->work.instances_emitted, 3U);
        EXPECT_EQ(pass->work.indices_emitted, 36U);
    }
    EXPECT_FALSE(original.catalog->passes[2].live);
    EXPECT_FALSE(original.passes[2].cpu_time_ms);
    const auto reordered = Observe(MakePlan(true, true, true));
    EXPECT_EQ(reordered.catalog->passes[0].instance_id, "synthetic/second");
    EXPECT_NE(FindGraphPass(original, "synthetic/first")->token,
              FindGraphPass(reordered, "synthetic/first")->token);
    const auto disabled = Observe(MakePlan(true, false));
    EXPECT_FALSE(disabled.catalog->passes[1].enabled);
    EXPECT_EQ(disabled.passes[1].outcome, RenderGraphPassOutcome::NotInPlan);
    EXPECT_FALSE(disabled.passes[1].cpu_time_ms);
    const auto removed = Observe(MakePlan(false));
    EXPECT_EQ(FindGraphPass(removed, "synthetic/second"), nullptr);
    EXPECT_NE(original.catalog->definition_hash, disabled.catalog->definition_hash);
    EXPECT_NE(original.catalog->definition_hash, removed.catalog->definition_hash);
    EXPECT_GT(original.catalog->passes[0].source_line, 0U);
}

TEST(RenderGraphObservation, RejectsAmbiguousInstanceAndMetricIdentities)
{
    RenderGraphBuilder graph;
    RenderGraphPassDesc desc{"A", RenderGraphPassCondition::Always, true, true};
    desc.observation.instance_id = "same";
    graph.AddPass(desc);
    desc.name = "B";
    graph.AddPass(desc);
    EXPECT_FALSE(graph.Compile().Succeeded());
    RenderGraphBuilder metrics;
    desc.observation.metrics = {{"duplicate"}, {"duplicate"}};
    metrics.AddPass(desc);
    EXPECT_FALSE(metrics.Compile().Succeeded());
}

TEST(RenderGraphObservation, DiscoversTypedCustomMetricsAndRejectsInvalidValues)
{
    RenderGraphBuilder graph;
    RenderGraphPassDesc desc{"ClusterPass", RenderGraphPassCondition::Always, true, true};
    desc.observation.metrics = {{"cluster_count", GraphMetricUnit::Count, GraphMetricAggregation::Sum, "cluster_builder"}};
    graph.AddPass(desc);
    auto plan = graph.Compile();
    ASSERT_TRUE(plan.Succeeded());
    auto probe = std::make_shared<kpengine::test::BackendProbe>();
    kpengine::test::FakeBackend backend(probe);
    RenderGraphBindings bindings;
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(*plan.graph, bindings, *backend.GetCommandRecorder()));
    ASSERT_TRUE(executor.ExecuteRenderer({}, [](const RenderGraphPassContext &context) {
        EXPECT_TRUE(context.RecordMetric("cluster_count", 3));
        EXPECT_TRUE(context.RecordMetric("cluster_count", 4));
        EXPECT_FALSE(context.RecordMetric("unknown", 1));
        EXPECT_FALSE(context.RecordMetric("cluster_count", std::numeric_limits<double>::infinity()));
        return true;
    }));
    EXPECT_TRUE(executor.Finalize().Succeeded());
    const auto json = Json::parse(SerializeGraphObservation(executor.GetObservation()));
    EXPECT_EQ(json["passes"][0]["metrics"]["cluster_count"], 7);
    EXPECT_EQ(json["passes"][0]["metric_descriptors"][0]["producer"], "cluster_builder");
    EXPECT_FALSE(json["passes"][0]["diagnostic"].get<std::string>().empty());
}

TEST(RenderGraphObservation, MeasuresFailureBeforeRecordingAndKeepsDependencyWitness)
{
    RenderGraphBuilder graph;
    auto first = graph.AddPass({"Producer", RenderGraphPassCondition::Always, true, true});
    auto second = graph.AddPass({"Consumer", RenderGraphPassCondition::Always, true, true});
    graph.AddDependency(second, first);
    auto plan = graph.Compile();
    ASSERT_TRUE(plan.Succeeded());
    auto probe = std::make_shared<kpengine::test::BackendProbe>();
    kpengine::test::FakeBackend backend(probe);
    RenderGraphBindings bindings;
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(*plan.graph, bindings, *backend.GetCommandRecorder()));
    int callbacks = 0;
    EXPECT_TRUE(executor.ExecuteRenderer([](const auto &) { return RenderGraphPassDisposition::Fail; },
        [&](const auto &) { ++callbacks; return true; }));
    EXPECT_FALSE(executor.Finalize().Succeeded());
    const auto frame = std::make_shared<const RenderGraphObservationFrame>(executor.GetObservation());
    EXPECT_EQ(frame->failure_stage, "recording");
    EXPECT_EQ(callbacks, 0);
    EXPECT_TRUE(frame->passes[0].cpu_time_ms);
    EXPECT_FALSE(frame->passes[1].cpu_time_ms);
    RenderGraphInspection inspector([frame] { return frame; });
    const auto token = Json::parse(inspector.Query({}).json)["snapshot_token"].get<std::string>();
    auto explanation = inspector.Query({"explain", token, {}, "consumer"});
    ASSERT_TRUE(explanation.succeeded);
    auto json = Json::parse(explanation.json);
    EXPECT_EQ(json["reason"], "failed_prerequisite");
    EXPECT_EQ(json["dependency_witnesses"][0]["id"], "producer");
    EXPECT_EQ(json["dependency_witnesses"][0]["kind"], "success_prerequisite");
}

TEST(RenderGraphObservation, CounterResetIsUnavailableRatherThanUnsignedUnderflow)
{
    auto plan = MakePlan(false);
    auto probe = std::make_shared<kpengine::test::BackendProbe>();
    kpengine::test::FakeBackend backend(probe);
    auto &recorder = static_cast<kpengine::test::FakeCommandRecorder &>(*backend.GetCommandRecorder());
    recorder.DrawIndexed(3, 1);
    RenderGraphBindings bindings;
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(plan, bindings, recorder));
    EXPECT_TRUE(executor.ExecuteRenderer({}, [&](const auto &) { recorder.ResetProfileCounters(); return true; }));
    EXPECT_TRUE(executor.Finalize().Succeeded());
    EXPECT_TRUE(executor.GetObservation().passes[0].counter_reset);
    EXPECT_FALSE(executor.GetObservation().passes[0].work_available);
}

TEST(RenderGraphObservation, ExternalScopesExposeRecorderDeltasWithExplicitCoverage)
{
    RenderGraphBuilder graph;
    graph.AddPass({"External", RenderGraphPassCondition::Always, true, true,
                   RenderGraphPassOwner::External, true});
    auto plan = graph.Compile();
    ASSERT_TRUE(plan.Succeeded());
    auto probe = std::make_shared<kpengine::test::BackendProbe>();
    kpengine::test::FakeBackend backend(probe);
    RenderGraphBindings bindings;
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(*plan.graph, bindings, *backend.GetCommandRecorder()));
    EXPECT_TRUE(executor.ExecuteRenderer({}, [](const auto &) { return true; }));
    EXPECT_TRUE(executor.ExecuteExternal([&] { backend.GetCommandRecorder()->DrawIndexed(3, 2); }, {}, {}));
    EXPECT_TRUE(executor.Finalize().Succeeded());
    const auto json = Json::parse(SerializeGraphObservation(executor.GetObservation()));
    EXPECT_EQ(json["passes"][0]["work"]["draw_calls"], 1);
    EXPECT_EQ(json["passes"][0]["work"]["coverage"], "common_recorder_only");
}

TEST(RenderGraphObservation, CpuOnlyCursorAlsoMeasuresItsExternalTerminal)
{
    RenderGraphBuilder graph;
    graph.AddPass({"External", RenderGraphPassCondition::Always, true, true,
                   RenderGraphPassOwner::External, true});
    const auto plan = graph.Compile();
    ASSERT_TRUE(plan.Succeeded());
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(*plan.graph));
    EXPECT_TRUE(executor.ExecuteRenderer([](const auto &) { return true; }));
    EXPECT_TRUE(executor.ExecuteExternal([] {}));
    EXPECT_TRUE(executor.Finalize().Succeeded());
    EXPECT_TRUE(executor.GetObservation().passes[0].cpu_time_ms);
    EXPECT_FALSE(executor.GetObservation().passes[0].work_available);
}

TEST(RenderGraphObservation, JoinsDelayedQueriesByFrameGenerationAndSubmissionAcrossPlanChanges)
{
    const auto first_plan = MakePlan();
    const auto second_plan = MakePlan(false);
    auto first = Observe(first_plan, 10), second = Observe(second_plan, 11);
    Pending(first); Pending(second);
    RenderGraphObservationCollector collector;
    collector.Publish(first, {}, 100);
    std::vector<graphics::GpuProfileTiming> timings{
        {0, 0, 10, first_plan.GraphId(), 100, true},
        {1, 2000000, 10, first_plan.GraphId(), 99},
        {1, 1000000, 10, first_plan.GraphId(), 100},
        {2, 3000000, 10, first_plan.GraphId(), 100},
        {0, 0, 10, first_plan.GraphId(), 100, true}};
    const auto published = collector.Publish(second, timings, 101);
    ASSERT_TRUE(published);
    EXPECT_EQ(published->cpu_frame, 10U);
    EXPECT_EQ(published->catalog->generation, first_plan.GraphId());
    EXPECT_DOUBLE_EQ(*published->passes[0].gpu_time_ms, 1.0);
    EXPECT_DOUBLE_EQ(*published->passes[1].gpu_time_ms, 3.0);
    EXPECT_DOUBLE_EQ(*published->gpu_scope_sum_ms, 4.0);
    EXPECT_EQ(published->gpu_coverage, "complete");
    EXPECT_NE(FindGraphPass(*published, "synthetic/second"), nullptr);
}

TEST(RenderGraphObservation, PartialAndExpiredGpuCoverageNeverMasqueradeAsZero)
{
    const auto plan = MakePlan();
    auto frame = Observe(plan, 1); Pending(frame);
    RenderGraphObservationCollector collector;
    collector.Publish(frame, {}, 1);
    std::vector<graphics::GpuProfileTiming> timings{{1, 1000000, 1, plan.GraphId(), 1},
                                                 {0, 0, 1, plan.GraphId(), 1, true}};
    auto next = Observe(plan, 2); Pending(next);
    auto result = collector.Publish(next, timings, 2);
    ASSERT_TRUE(result);
    EXPECT_EQ(result->gpu_coverage, "partial");
    EXPECT_FALSE(result->gpu_scope_sum_ms);
    EXPECT_EQ(result->passes[1].gpu_availability, "unavailable");
    for (uint64_t i = 3; i < 14; ++i)
    { auto current = Observe(plan, i); Pending(current); result = collector.Publish(std::move(current), {}, i); }
    ASSERT_TRUE(result);
    EXPECT_EQ(result->gpu_coverage, "retention_expired");
    EXPECT_FALSE(result->gpu_scope_sum_ms);
}

TEST(RenderGraphObservation, CapacityExhaustionKeepsEveryCpuInstanceVisible)
{
    RenderGraphBuilder graph;
    for (size_t i = 0; i <= graphics::kMaxGpuProfilePasses; ++i)
        graph.AddPass({"Pass" + std::to_string(i), RenderGraphPassCondition::Always, true, true});
    auto plan = graph.Compile();
    ASSERT_TRUE(plan.Succeeded());
    const auto frame = Observe(*plan.graph);
    EXPECT_EQ(frame.passes.size(), graphics::kMaxGpuProfilePasses + 1);
    EXPECT_EQ(frame.gpu_coverage, "capacity_exceeded");
    EXPECT_TRUE(frame.passes.back().cpu_time_ms);
    const auto json = Json::parse(SerializeGraphObservation(frame, 256, 1));
    ASSERT_EQ(json["passes"].size(), 1U);
    EXPECT_TRUE(json["passes"][0]["gpu"]["ms"].is_null());
}

TEST(RenderGraphObservation, BusyCurrentRingDoesNotHideAValidDelayedGpuFrame)
{
    const auto plan = MakePlan(false);
    auto first = Observe(plan, 1);
    Pending(first);
    RenderGraphObservationCollector collector;
    collector.Publish(first, {}, 1);
    auto busy = Observe(plan, 2);
    busy.gpu_coverage = "query_ring_busy";
    const std::vector<graphics::GpuProfileTiming> completed{
        {1, 1000000, 1, plan.GraphId(), 1}, {0, 0, 1, plan.GraphId(), 1, true}};
    const auto result = collector.Publish(std::move(busy), completed, 2);
    ASSERT_TRUE(result);
    EXPECT_EQ(result->cpu_frame, 1U);
    EXPECT_DOUBLE_EQ(*result->passes[0].gpu_time_ms, 1.0);
}

TEST(RenderGraphInspection, PinsPagesDiffsAndExpiresSnapshotsWithoutReadingLivePasses)
{
    auto source = std::make_shared<const RenderGraphObservationFrame>(Observe(MakePlan()));
    RenderGraphInspection inspector([&] { return source; });
    auto first = inspector.Query({});
    ASSERT_TRUE(first.succeeded);
    const auto token = Json::parse(first.json)["snapshot_token"].get<std::string>();
    source = std::make_shared<const RenderGraphObservationFrame>(Observe(MakePlan(false), 20));
    const auto other = Json::parse(inspector.Query({}).json)["snapshot_token"].get<std::string>();
    EXPECT_TRUE(inspector.Query({"pass", token, {}, "synthetic/second"}).succeeded);
    EXPECT_FALSE(inspector.Query({"pass", other, {}, "synthetic/second"}).succeeded);
    auto diff = inspector.Query({"diff", token, other});
    ASSERT_TRUE(diff.succeeded);
    EXPECT_GE(Json::parse(diff.json)["change_count"].get<size_t>(), 1U);
    EXPECT_EQ(inspector.Query({"snapshot", token, {}, {}, 0, 65}).code, "invalid_page_size");
    auto page = Json::parse(inspector.Query({"snapshot", token, {}, {}, 1, 1}).json);
    EXPECT_EQ(page["passes"][0]["id"], "synthetic/second");
    EXPECT_EQ(page["next_offset"], 2);
    for (size_t i = 0; i < RenderGraphInspection::kSnapshotCapacity; ++i) ASSERT_TRUE(inspector.Query({}).succeeded);
    EXPECT_EQ(inspector.Query({"pass", token, {}, "synthetic/first"}).code, "snapshot_expired_or_unknown");
}

TEST(RenderGraphObservation, ResourceVersionsShareOneOpaquePhysicalGroupAndRetainExports)
{
    auto probe = std::make_shared<kpengine::test::BackendProbe>();
    kpengine::test::FakeBackend backend(probe);
    RendererFrameTargets targets;
    targets.Initialize(backend, 320, 200);
    auto *target = targets.GetTarget(RenderTargetName::SceneColor);
    auto *gbuffer = targets.GetTarget(RenderTargetName::GBuffer);
    EXPECT_EQ(gbuffer->GetFootprint().payload_bytes,
        gbuffer->GetColorFootprint().payload_bytes + uint64_t(320) * 200 * 4);
    RenderGraphBuilder graph;
    const auto imported = graph.ImportTexture("Color");
    graph.DescribeTexture(imported, target->GetDescription());
    const auto pass = graph.AddPass({"Draw", RenderGraphPassCondition::Always, true, true});
    const auto output = graph.WriteTexture(pass, imported, RenderGraphUsage::ColorAttachment);
    ASSERT_TRUE(output);
    ASSERT_TRUE(graph.ExportTexture(*output, "scene_color"));
    auto plan = graph.Compile();
    ASSERT_TRUE(plan.Succeeded());
    RenderGraphBindings bindings;
    std::string error;
    ASSERT_TRUE(bindings.AddTexture(*output, RenderFrameResourceRole::SceneColor, target, error));
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(*plan.graph, bindings, *backend.GetCommandRecorder()));
    EXPECT_TRUE(executor.ExecuteRenderer({}, [](const auto &) { return true; }));
    EXPECT_TRUE(executor.Finalize().Succeeded());
    const auto &frame = executor.GetObservation();
    ASSERT_EQ(frame.resources.size(), 2U);
    EXPECT_EQ(frame.resources[0].physical_group, frame.resources[1].physical_group);
    EXPECT_EQ(frame.unique_estimated_bytes, frame.resources[1].estimated_bytes);
    EXPECT_EQ(frame.catalog->resources[1].exports.front(), "scene_color");
    EXPECT_EQ(frame.catalog->resources[1].producer_token, 1U);
    EXPECT_TRUE(frame.catalog->resources[0].imported);


}

TEST(RenderGraphInspection, RetainsFailedFrameAfterRecoveryAndPinsItsOriginalIdentity)
{
    const auto plan = MakePlan(false);
    auto failure = Observe(plan, 30);
    failure.frame_succeeded = false;
    failure.failure_stage = "binding_validation";
    failure.diagnostic = "invalid binding";
    RenderGraphObservationCollector collector;
    collector.Publish(std::move(failure), {}, 1);
    auto recovered = Observe(plan, 31);
    collector.Publish(std::move(recovered), {}, 2);
    ASSERT_TRUE(collector.LastFailure());
    EXPECT_EQ(collector.LastFailure()->cpu_frame, 30U);
    RenderGraphInspection inspector([] { return std::shared_ptr<const RenderGraphObservationFrame>{}; },
        [&] { return collector.LastFailure(); });
    GraphInspectionRequest request;
    request.kind = "last_failure";
    auto result = inspector.Query(request);
    ASSERT_TRUE(result.succeeded);
    const auto json = Json::parse(result.json);
    EXPECT_EQ(json["cpu_frame"], 30);
    EXPECT_EQ(json["failure_stage"], "binding_validation");
}

TEST(RenderGraphInspection, RetainsOneFramePassAfterItIsDisabledWithoutMixingItsCatalog)
{
    const auto initial_plan = MakePlan();
    const auto disabled_plan = MakePlan(true, false);
    auto initial = Observe(initial_plan, 10);
    Pending(initial);
    RenderGraphObservationCollector collector;
    collector.Publish(std::move(initial), {}, 10);
    const std::vector<graphics::GpuProfileTiming> timings{
        {1, 1000000, 10, initial_plan.GraphId(), 10}, {2, 2000000, 10, initial_plan.GraphId(), 10},
        {0, 0, 10, initial_plan.GraphId(), 10, true}};
    collector.Publish(Observe(disabled_plan, 11), timings, 11);
    auto current = collector.Publish(Observe(disabled_plan, 12), {}, 12);
    ASSERT_EQ(current->cpu_frame, 12U);
    EXPECT_FALSE(current->catalog->passes[1].enabled);
    RenderGraphInspection inspector([&] { return current; });
    GraphInspectionRequest request;
    request.pass_id = "synthetic/second";
    const auto result = inspector.Query(request);
    ASSERT_TRUE(result.succeeded);
    const auto json = Json::parse(result.json);
    EXPECT_EQ(json["cpu_frame"], 10);
    EXPECT_EQ(json["generation"], initial_plan.GraphId());
    EXPECT_EQ(json["passes"][1]["gpu"]["ms"], 2);
    EXPECT_TRUE(json["passes"][1]["enabled"]);
    EXPECT_NE(json["definition_hash"], current->catalog->definition_hash);
}

TEST(RenderGraphObservation, OutcomeArchiveIsBoundedAndHasNoSharedOwnershipCycle)
{
    RenderGraphBuilder many;
    for (size_t i = 0; i <= RenderGraphObservationCollector::kArchiveCapacity; ++i)
        many.AddPass({"Pass" + std::to_string(i), RenderGraphPassCondition::Always, true, true});
    auto plan = many.Compile();
    ASSERT_TRUE(plan.Succeeded());
    RenderGraphObservationCollector collector;
    auto current = collector.Publish(Observe(*plan.graph, 1), {}, 1);
    ASSERT_TRUE(current->archive);
    EXPECT_EQ(current->archive->entries.size(), RenderGraphObservationCollector::kArchiveCapacity);
    EXPECT_GT(current->archive->evictions, 0U);
    auto weak_base = std::weak_ptr(current->archive->entries.front().frame);
    EXPECT_FALSE(current->archive->entries.front().frame->archive);
    RenderGraphBuilder empty;
    const auto empty_plan = empty.Compile();
    ASSERT_TRUE(empty_plan.Succeeded());
    current = collector.Publish(Observe(*empty_plan.graph, 2), {}, 2);
    {
        RenderGraphInspection inspector([&] { return current; });
        GraphInspectionRequest request;
        request.pass_id = "pass0";
        EXPECT_EQ(inspector.Query(request).code, "matching_observation_expired_or_unavailable");
        request.pass_id = "pass256";
        EXPECT_TRUE(inspector.Query(request).succeeded);
    }
    collector.Reset();
    current.reset();
    EXPECT_TRUE(weak_base.expired());
}
