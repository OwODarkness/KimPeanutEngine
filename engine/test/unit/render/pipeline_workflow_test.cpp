#include <gtest/gtest.h>
#include "pipeline_workflow/pipeline_workflow.h"
#include "render/command/pipeline_workflow_commands.h"
#include "asset/pipeline_workspace.h"
#include "config/path.h"
#include <atomic>
#include <chrono>
#include <fstream>
#include <thread>
#include <nlohmann/json.hpp>

namespace
{
    using namespace kpengine;
    using Json = nlohmann::json;
    namespace fs = std::filesystem;
    class PipelineWorkflowTest : public ::testing::Test
    {
    protected:
        // Self-contained roots for a custom workspace, independent of local validation exports.
        static constexpr const char *roots[] = {
            "scene3d", "raster", "path_tracing", "gi0", "gi0_constant", "gi1",
            "gi2", "gi3", "gi4", "gi5", "gi5_cornell"
        };

        void SetUp() override
        {
            static std::atomic<uint64_t> serial = 0;
            folder = project_root / "build/rg36-tests" / (std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" + std::to_string(++serial));
            const auto inputs = project_root / "asset/pipeline";
            const auto sources = folder / "sources";
            fs::create_directories(sources);
            for (const auto *library : {"features", "raster", "path_tracing"})
                fs::copy(inputs / library, sources / library, fs::copy_options::recursive);
            for (const auto *root : roots)
                fs::copy_file(inputs / (std::string(root) + ".renderpipeline"), sources / (std::string(root) + ".renderpipeline"));
            options.source_root = (folder / "sources").string(); options.storage_root = (folder / "records").string();
            options.executable_identity = "test-executable";
            workflow = std::make_unique<runtime::PipelineWorkflow>(options);
        }
        Json Call(Json request) { return Json::parse(workflow->Execute(request.dump())); }
        Json Describe(const std::string &context = "raster")
        { return Call({{"op", "describe"}, {"root", "raster.renderpipeline"}, {"context", context}, {"component", "raster/taa"}}); }
        Json Candidate(const Json &description, double scale = 0.5)
        {
            return {{"op", "validate"}, {"root", "raster.renderpipeline"}, {"context", description.at("context")}, {"expected_revision", description.at("base_revision")},
                {"instance_parameters", {{"raster/taa", {{"history_weight_scale", scale}}}}}};
        }
        Json Wait(Json value)
        {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while (value.value("status", "") == "local_valid_pending_graph" && std::chrono::steady_clock::now() < deadline)
            { std::this_thread::sleep_for(std::chrono::milliseconds(2)); value = Call({{"op", "status"}, {"ticket", value.at("ticket")}}); }
            return value;
        }
        Json Read(const std::string &relative)
        { std::ifstream input(folder / "sources" / relative); return Json::parse(input); }
        fs::path folder;
        runtime::PipelineWorkflowOptions options;
        std::unique_ptr<runtime::PipelineWorkflow> workflow;
    };
}

TEST_F(PipelineWorkflowTest, DiscoversOwnerInterfaceConsumersAndStaticAbi)
{
    const auto description = Describe();
    ASSERT_TRUE(description.contains("source")) << description;
    EXPECT_TRUE(description.at("source").get<std::string>().ends_with("features/temporal_aa/temporal_aa.renderpipeline"));
    EXPECT_EQ(description.at("interface").at("parameters").at("history_weight_scale").at("maximum"), 1.0);
    EXPECT_GE(description.at("consumers").size(), 2);
    EXPECT_EQ(description.at("active_state"), "renderer_not_attached");
    const auto index = Call({{"op", "index"}});
    EXPECT_EQ(index.at("roots").size(), std::size(roots));
    EXPECT_EQ(index.at("coverage").at("other_mounts_scanned"), false);
    EXPECT_TRUE(index.at("diagnostics").empty()) << index.at("diagnostics");
    const auto cached = Call({{"op", "index"}, {"refresh", false}});
    EXPECT_EQ(cached.at("index_revision"), index.at("index_revision"));
    EXPECT_EQ(cached.at("freshness"), "not_rechecked");
    const auto catalog = Call({{"op", "catalog"}});
    EXPECT_EQ(catalog.at("native_abi"), description.at("native_abi"));
    for (const auto &contract : catalog.at("contracts")) EXPECT_FALSE(contract.contains("can_instantiate"));
}

TEST_F(PipelineWorkflowTest, InstanceOverlayIsImmutableHistoryAwareAndColdEquivalent)
{
    const auto description = Describe(); const auto original = Read("features/temporal_aa/temporal_aa.renderpipeline");
    auto request = Candidate(description); request["compare_cold"] = true;
    const auto pending = Call(request);
    ASSERT_EQ(pending.at("status"), "local_valid_pending_graph") << pending;
    EXPECT_FALSE(pending.at("gpu_ready").get<bool>());
    const auto ready = Wait(pending);
    ASSERT_EQ(ready.at("status"), "graph_valid") << ready.value("diagnostics", Json());
    EXPECT_EQ(ready.at("cold_full_equivalent"), true);
    EXPECT_EQ(ready.at("impact").at("gpu_history_decision_required"), true);
    EXPECT_EQ(ready.at("impact").at("parameter_changes").at(0).at("after"), 0.5);
    EXPECT_EQ(Read("features/temporal_aa/temporal_aa.renderpipeline"), original);
    EXPECT_TRUE(fs::exists(folder / "records/candidates" / (ready.at("ticket").get<std::string>() + "-source.json")));
    const auto trial = Call({{"op", "test-recipe"}, {"ticket", ready.at("ticket")}, {"recipe", "taa-history"}, {"gpu", true}});
    EXPECT_EQ(trial.at("status"), "blocked_rg4_transaction"); EXPECT_TRUE(trial.at("captures").empty());
    auto disabled = Read("raster.renderpipeline"); disabled["features"]["taa"] = false;
    request = Candidate(description); request["source_overlays"] = {{"raster.renderpipeline", disabled.dump()}};
    const auto valid_graph = Wait(Call(request));
    ASSERT_EQ(valid_graph.at("status"), "graph_valid");
    EXPECT_EQ(Call({{"op", "test-recipe"}, {"ticket", valid_graph.at("ticket")}, {"recipe", "taa-history"}}).at("code"), "recipe_inputs");
}

TEST_F(PipelineWorkflowTest, RejectsStaleBasesScopesRangesAndContextCrossTalk)
{
    const auto description = Describe(); auto request = Candidate(description);
    request["expected_revision"] = "old"; EXPECT_EQ(Call(request).at("code"), "stale_base");
    request = Candidate(description, 2.0); EXPECT_EQ(Call(request).at("status"), "rejected");
    request = Candidate(description); request["instance_parameters"] = {{"missing", {{"history_weight_scale", 0.5}}}};
    EXPECT_EQ(Call(request).at("code"), "composition");
    EXPECT_EQ(Call({{"op", "describe"}, {"root", "scene3d.renderpipeline"}, {"context", "raster"}}).at("status"), "rejected");
    EXPECT_EQ(Call({{"op", "describe"}, {"root", "../outside.renderpipeline"}}).at("status"), "rejected");
    EXPECT_EQ(Json::parse(workflow->Execute("{\"op\":\"index\",\"op\":\"catalog\"}")).at("status"), "rejected");
}

TEST_F(PipelineWorkflowTest, ExactSignaturesSurviveInjectedHashCollisionAndSupersession)
{
    options.diagnostic_key = [](std::string_view) { return std::string("collision"); };
    workflow = std::make_unique<runtime::PipelineWorkflow>(options);
    const auto description = Describe();
    const auto first = Wait(Call(Candidate(description, 0.2)));
    ASSERT_EQ(first.at("status"), "graph_valid");
    const auto second = Wait(Call(Candidate(description, 0.8)));
    ASSERT_EQ(second.at("status"), "graph_valid");
    EXPECT_FALSE(second.at("cache").at("assembled_reused").get<bool>());
    EXPECT_GT(second.at("cache").at("diagnostic_hash_collisions").get<uint64_t>(), 0);
    EXPECT_NE(first.at("candidate_revision"), second.at("candidate_revision"));
    EXPECT_EQ(Call({{"op", "status"}, {"ticket", first.at("ticket")}}).at("status"), "superseded");
    const auto repeated = Wait(Call(Candidate(description, 0.2)));
    EXPECT_TRUE(repeated.at("cache").at("assembled_reused").get<bool>());
    EXPECT_TRUE(Call(Candidate(description, 0.2)).at("request_coalesced").get<bool>());
}

TEST_F(PipelineWorkflowTest, StructuralAndSharedStorageEditsRequireAssembledCheck)
{
    const auto description = Describe();
    for (bool shared_storage : {false, true})
    {
        auto source = Read("features/ssao/ssao.renderpipeline");
        if (shared_storage) source["passes"][1]["outputs"]["ao"]["resource"] = "$resources.ao_raw";
        else source["passes"][1]["inputs"]["raw"] = "ssao_filter.ao";
        auto request = Candidate(description);
        request["source_overlays"] = {{"features/ssao/ssao.renderpipeline", source.dump()}};
        request["compare_cold"] = true;
        const auto pending = Call(request);
        ASSERT_EQ(pending.at("status"), "local_valid_pending_graph") << pending;
        EXPECT_TRUE(pending.at("impact").at("structural").get<bool>());
        const auto result = Wait(pending);
        EXPECT_EQ(result.at("status"), "rejected") << result;
        EXPECT_FALSE(result.at("diagnostics").empty());
        EXPECT_FALSE(result.at("checks_not_certified").empty());
        EXPECT_EQ(result.at("cold_full_equivalent"), true);
    }
}

TEST_F(PipelineWorkflowTest, PublicInterfaceInvalidatesConsumersAndPrivatePortsFail)
{
    const auto description = Describe(); auto source = Read("features/ssao/ssao.renderpipeline");
    source["interface"]["inputs"]["gbuffer"]["optional"] = true;
    auto request = Candidate(description); request["source_overlays"] = {{"features/ssao/ssao.renderpipeline", source.dump()}};
    request["compare_cold"] = true;
    const auto result = Wait(Call(request));
    ASSERT_EQ(result.at("status"), "graph_valid") << result;
    EXPECT_EQ(result.at("impact").at("interface_changed").size(), 1);
    EXPECT_FALSE(result.at("impact").at("covered_consumers").empty());
    EXPECT_EQ(result.at("cold_full_equivalent"), true);
    source["interface"]["inputs"].erase("gbuffer");
    request["source_overlays"] = {{"features/ssao/ssao.renderpipeline", source.dump()}};
    EXPECT_EQ(Call(request).at("status"), "rejected");
}

TEST_F(PipelineWorkflowTest, NativeCommandsShareWorkflowAndRegistrationLifetime)
{
    using namespace runtime::command;
    CommandRegistry registry;
    {
        auto registration = render::RegisterPipelineWorkflowCommands(registry, [this](std::string_view request) { return workflow->Execute(request); });
        ASSERT_TRUE(registration.succeeded) << registration.diagnostic;
        const auto result = registry.Execute({"render.pipeline.describe", {{"request_json", Json{{"context", "native"}, {"root", "raster.renderpipeline"}, {"component", "raster/ssao"}}.dump()}}}, {CommandOrigin::Test, {}});
        ASSERT_EQ(result.status, CommandStatus::Success) << result.message;
        EXPECT_EQ(Json::parse(result.structured_json.at("pipeline")).at("component"), "raster/ssao");
    }
    EXPECT_FALSE(registry.Find("render.pipeline.describe").has_value());
}

TEST_F(PipelineWorkflowTest, TwentyWarmCpuEditsReuseParsingWithoutRestartAndHistoricalTicketsAreExplicit)
{
    const auto description = Describe(); Json latest;
    for (int i = 0; i < 20; ++i)
    {
        auto request = Candidate(description, static_cast<double>(i) / 20.0);
        latest = Wait(Call(request));
        ASSERT_EQ(latest.at("status"), "graph_valid") << latest.value("diagnostics", Json());
        EXPECT_EQ(latest.at("source_cache").at("parsed_sources"), 0);
        EXPECT_FALSE(latest.at("gpu_ready").get<bool>());
    }
    const auto ticket = latest.at("ticket");
    workflow = std::make_unique<runtime::PipelineWorkflow>(options);
    const auto old = Call({{"op", "status"}, {"ticket", ticket}});
    EXPECT_EQ(old.at("historical"), true);
    options.executable_identity = "different-executable";
    workflow = std::make_unique<runtime::PipelineWorkflow>(options);
    EXPECT_EQ(Call({{"op", "status"}, {"ticket", ticket}}).at("status"), "stale_certificate");
}

TEST_F(PipelineWorkflowTest, SourceCacheReusesExactBytesAndColdCaptureBypassesIt)
{
    asset::PipelineWorkspace workspace(options.source_root, options.storage_root);
    std::vector<data::PipelineDiagnostic> diagnostics;
    const auto first = workspace.Capture("raster.renderpipeline", diagnostics); ASSERT_TRUE(first);
    const auto warm = workspace.Capture("raster.renderpipeline", diagnostics); ASSERT_TRUE(warm);
    EXPECT_EQ(warm->parsed_sources, 0); EXPECT_EQ(warm->reused_sources, first->documents.size());
    const auto cold = workspace.Capture("raster.renderpipeline", diagnostics, {}, true); ASSERT_TRUE(cold);
    EXPECT_EQ(cold->parsed_sources, first->documents.size());
    EXPECT_EQ(asset::PipelineWorkspace::SourceSignature(*cold), asset::PipelineWorkspace::SourceSignature(*warm));
    std::string error; EXPECT_FALSE(workspace.Store("../escape.json", "{}", error));
}

TEST_F(PipelineWorkflowTest, FactoryAvailabilityIsSeparateFromStaticAbi)
{
    render::NativePipelinePassContract contract;
    contract.type = "test.noop"; contract.owner = "Test"; contract.side_effect = true;
    render::NativePipelinePassCatalog offline, attached; std::string error;
    ASSERT_TRUE(offline.Register(contract, error));
    contract.create = [](const render::PipelineInstanceBindings &, std::string &) -> render::PipelineRecordCallback {
        return [](const render::RenderGraphPassContext &) { return true; };
    };
    ASSERT_TRUE(attached.Register(contract, error));
    EXPECT_NE(offline.Describe(), attached.Describe());
    EXPECT_EQ(offline.DescribeStatic(), attached.DescribeStatic());
    contract.type = "test.invalid"; contract.parameters["bad"].impact = static_cast<render::PipelineParameterContract::Impact>(255);
    EXPECT_FALSE(attached.Register(contract, error));
}

TEST_F(PipelineWorkflowTest, SourceChangesRejectStaleExperimentAndEpochInputsInvalidateCache)
{
    auto description = Describe();
    auto source = Read("features/temporal_aa/temporal_aa.renderpipeline");
    source["interface"]["parameters"]["history_weight_scale"]["default"] = 0.9;
    { std::ofstream output(folder / "sources/features/temporal_aa/temporal_aa.renderpipeline"); output << source.dump(); }
    EXPECT_EQ(Call(Candidate(description)).at("code"), "stale_workspace");
    auto source_edit = Candidate(description); source_edit.erase("instance_parameters");
    EXPECT_EQ(Wait(Call(source_edit)).at("status"), "graph_valid");
    description = Describe();
    const auto first = Wait(Call(Candidate(description)));
    ASSERT_EQ(first.at("status"), "graph_valid");
    auto resized = Candidate(description); resized["width"] = 640;
    const auto second = Wait(Call(resized));
    ASSERT_EQ(second.at("status"), "graph_valid");
    EXPECT_FALSE(second.at("cache").at("assembled_reused").get<bool>());
    EXPECT_NE(first.at("candidate_revision"), second.at("candidate_revision"));
    EXPECT_EQ(Call({{"op", "test-recipe"}, {"ticket", second.at("ticket")}, {"recipe", "taa-history"}}).at("code"), "recipe_inputs");
    EXPECT_EQ(Call({{"op", "discard"}, {"ticket", second.at("ticket")}}).at("status"), "discarded");
}

TEST_F(PipelineWorkflowTest, RuntimeReceivesOnlyCompletedImmutableLocalTickets)
{
    std::shared_ptr<const data::PipelineArtifact> forwarded;
    Json envelope;
    options.live_execute = [&](std::string_view text, auto artifact) {
        envelope = Json::parse(text); forwarded = std::move(artifact);
        return Json{{"status", "queued"}}.dump();
    };
    workflow = std::make_unique<runtime::PipelineWorkflow>(options);
    EXPECT_EQ(Call({{"op", "activate"}, {"ticket", "unknown"}}).at("code"), "cpu_not_valid");
    const auto description = Describe();
    const auto candidate = Wait(Call(Candidate(description)));
    ASSERT_EQ(candidate.at("status"), "graph_valid");
    const auto queued = Call({{"op", "activate"}, {"ticket", candidate.at("ticket")},
        {"renderer_context", 3}, {"expected_root", "accepted.renderpipeline"}, {"expected_active_revision", "accepted"}});
    EXPECT_EQ(queued.at("status"), "queued"); ASSERT_TRUE(forwarded);
    EXPECT_EQ(forwarded->document->schema_version, 1);
    EXPECT_EQ(envelope.at("candidate_revision"), candidate.at("candidate_revision"));
    EXPECT_EQ(envelope.at("expected_active_revision"), "accepted");
    Call({{"op", "discard"}, {"ticket", candidate.at("ticket")}});
    EXPECT_EQ(Call({{"op", "activate"}, {"ticket", candidate.at("ticket")}}).at("code"), "cpu_not_valid");
}

TEST_F(PipelineWorkflowTest, OfflineActivationCannotPublishHistoricalCertificates)
{
    EXPECT_EQ(Call({{"op", "activate"}, {"ticket", "historical"}}).at("code"), "runtime_unattached");
    EXPECT_EQ(Call({{"op", "rollback"}}).at("code"), "runtime_unattached");
}

TEST_F(PipelineWorkflowTest, FreshGpuExperimentTicketReusesUnchangedFullValidation)
{
    const auto description = Describe(); const auto first = Wait(Call(Candidate(description)));
    auto request = Candidate(description); request["new_ticket"] = true;
    const auto second = Wait(Call(request));
    ASSERT_EQ(second.at("status"), "graph_valid");
    EXPECT_NE(second.at("ticket"), first.at("ticket"));
    EXPECT_EQ(second.at("candidate_revision"), first.at("candidate_revision"));
    EXPECT_TRUE(second.at("cache").at("assembled_reused").get<bool>());
}
