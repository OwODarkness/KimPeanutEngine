#include <gtest/gtest.h>
#include "render/pipeline_activation.h"
#include "render/deferred_renderer.h"
#include "support/fake_render_backend.h"
#include <nlohmann/json.hpp>

namespace
{
    using namespace kpengine;
    using Json = nlohmann::json;
    std::shared_ptr<data::PipelineArtifact> Artifact(std::string revision)
    {
        auto artifact = std::make_shared<data::PipelineArtifact>();
        auto document = std::make_shared<data::PipelineDocument>();
        document->source = "root.renderpipeline";
        artifact->document = document; artifact->definition_hash = std::move(revision);
        return artifact;
    }
    class PipelineActivationTest : public testing::Test
    {
    protected:
        void SetUp() override
        {
            active = std::make_unique<render::DeferredRenderer>(); original = active.get();
            controller.Initialize(7, Artifact("initial"));
            Tick(); controller.CompleteFrame(active, true, true, 3, {});
        }
        void Tick(uint64_t epoch = 0, graphics::Extent2D extent = {64, 64})
        {
            controller.BeginFrame(active, backend, extent, epoch, [&](auto, std::string &error) {
                ++preparations;
                if (fail_preparation) { error = "injected preparation failure"; return std::unique_ptr<render::DeferredRenderer>{}; }
                return std::make_unique<render::DeferredRenderer>();
            });
        }
        Json Request(std::string id = "one", std::string op = "activate")
        { return {{"op", op}, {"ticket", id}, {"renderer_context", 7}, {"expected_root", "root.renderpipeline"},
            {"expected_active_revision", "initial"}, {"candidate_revision", id + "-revision"}, {"frame_budget", 3}}; }
        Json Call(Json request, std::shared_ptr<const data::PipelineArtifact> artifact = Artifact("candidate"))
        { return Json::parse(controller.Execute(request.dump(), std::move(artifact))); }
        Json Status(std::string id = "") { return Call({{"op", "status"}, {"ticket", id}}, {}); }
        render::PipelineActivation controller;
        std::shared_ptr<test::BackendProbe> probe = std::make_shared<test::BackendProbe>();
        test::FakeBackend backend{probe};
        std::unique_ptr<render::DeferredRenderer> active;
        render::DeferredRenderer *original = nullptr;
        int preparations = 0;
        bool fail_preparation = false;
    };
}

TEST_F(PipelineActivationTest, RejectsStaleAndForeignRequestsBeforeGpuWork)
{
    for (const auto &field : {"expected_active_revision", "expected_root"})
    { auto request = Request(); request[field] = "stale"; EXPECT_EQ(Call(request).at("code"), "stale_active"); }
    auto request = Request(); request["renderer_context"] = 8;
    EXPECT_EQ(Call(request).at("code"), "context"); Tick(); EXPECT_EQ(preparations, 0);
}

TEST_F(PipelineActivationTest, CoalescesQueuedCandidatesWithTerminalSupersession)
{
    EXPECT_EQ(Call(Request("one")).at("status"), "queued");
    EXPECT_EQ(Call(Request("two")).at("status"), "queued");
    EXPECT_EQ(Status("one").at("candidate").at("status"), "superseded");
    Tick(); EXPECT_EQ(preparations, 1); EXPECT_EQ(Status().at("trial_candidate"), "two");
}

TEST_F(PipelineActivationTest, PreparationFailureKeepsAcceptedOwnerAndRevision)
{
    fail_preparation = true; Call(Request()); Tick();
    EXPECT_EQ(active.get(), original); EXPECT_EQ(Status().at("active_revision"), "initial");
    EXPECT_EQ(Status("one").at("candidate").at("status"), "rejected");
}

TEST_F(PipelineActivationTest, TrialPinsPresentationUntilRecordingAndSubmissionAreAccepted)
{
    Call(Request()); Tick(); ASSERT_NE(active.get(), original);
    EXPECT_EQ(controller.Presentation(active.get()), original);
    EXPECT_EQ(Status().at("active_revision"), "initial");
    controller.CompleteFrame(active, true, true, 10, {});
    EXPECT_EQ(Status().at("active_revision"), "one-revision");
    EXPECT_EQ(controller.Presentation(active.get()), active.get());
    EXPECT_EQ(Status("one").at("candidate").at("gpu_completed"), false);
    probe->completed_submission_serial = 10; Tick();
    EXPECT_EQ(Status("one").at("candidate").at("gpu_completed"), true);
}

TEST_F(PipelineActivationTest, RequiredFailureRestoresLastGoodAndQuarantinesSubmittedCandidate)
{
    Call(Request()); Tick(); controller.CompleteFrame(active, false, true, 10, {});
    EXPECT_EQ(active.get(), original); EXPECT_EQ(Status("one").at("candidate").at("status"), "failed");
    probe->completed_submission_serial = 9; Tick(); EXPECT_EQ(Status().at("retired_generations"), 1);
    probe->completed_submission_serial = 10; Tick(); EXPECT_EQ(Status().at("retired_generations"), 0);
    EXPECT_EQ(Status().at("retired_total"), 1);
}

TEST_F(PipelineActivationTest, SubmissionFailureNeverPromotesCandidate)
{
    Call(Request()); Tick(); controller.CompleteFrame(active, true, false, 3, {});
    EXPECT_EQ(active.get(), original); EXPECT_EQ(Status().at("active_revision"), "initial");
    EXPECT_EQ(Status("one").at("candidate").at("submission_accepted"), false);
}

TEST_F(PipelineActivationTest, TestRestoresAfterExactFrameBudget)
{
    Call(Request("one", "test")); Tick();
    for (uint64_t frame = 4; frame < 6; ++frame)
    { controller.CompleteFrame(active, true, true, frame, {}); EXPECT_TRUE(controller.IsTrial()); EXPECT_NE(active.get(), original); }
    controller.CompleteFrame(active, true, true, 6, {});
    EXPECT_FALSE(controller.IsTrial()); EXPECT_EQ(active.get(), original);
    EXPECT_EQ(Status("one").at("candidate").at("accepted_frames"), 3);
    EXPECT_EQ(Status("one").at("candidate").at("status"), "tested");
}

TEST_F(PipelineActivationTest, RetainedPresentationExtendsLifetimeThroughLabSubmission)
{
    Call(Request());
    Tick();
    controller.CompleteFrame(active, true, true, 10, {});
    controller.MarkPresentationSubmitted(14);
    auto request = Request("restore", "rollback");
    request["expected_active_revision"] = "one-revision";
    ASSERT_EQ(Call(request, {}).at("status"), "queued");
    Tick();
    ASSERT_EQ(active.get(), original);
    probe->completed_submission_serial = 13;
    Tick();
    EXPECT_EQ(Status().at("retired_generations"), 1);
    probe->completed_submission_serial = 14;
    Tick();
    EXPECT_EQ(Status().at("retired_generations"), 0);
}

TEST_F(PipelineActivationTest, RollbackRestoresCoherentRetainedGeneration)
{
    Call(Request()); Tick(); controller.CompleteFrame(active, true, true, 10, {});
    auto request = Request("restore", "rollback"); request["expected_active_revision"] = "one-revision";
    EXPECT_EQ(Call(request, {}).at("status"), "queued"); Tick();
    EXPECT_EQ(active.get(), original); EXPECT_EQ(Status().at("active_revision"), "initial");
    EXPECT_EQ(Status("restore").at("candidate").at("status"), "restored");
}

TEST_F(PipelineActivationTest, ResizeAndEpochChangesSupersedePendingBeforePreparation)
{
    Call(Request()); Tick(0, {80, 64}); EXPECT_EQ(preparations, 0);
    EXPECT_EQ(Status("one").at("candidate").at("status"), "superseded");
    Call(Request("two")); Tick(1, {80, 64}); EXPECT_EQ(preparations, 0);
    EXPECT_EQ(Status("two").at("candidate").at("status"), "superseded");
}

TEST_F(PipelineActivationTest, EpochChangeDuringBoundedTrialRestoresLastGood)
{
    Call(Request("one", "test")); Tick(); controller.CompleteFrame(active, true, true, 8, {});
    Tick(1); EXPECT_EQ(active.get(), original); EXPECT_FALSE(controller.IsTrial());
    EXPECT_EQ(Status("one").at("candidate").at("status"), "superseded");
}

TEST_F(PipelineActivationTest, ExtentChangeInvalidatesRollbackWithoutRelyingOnAnEpochBump)
{
    Call(Request()); Tick(); controller.CompleteFrame(active, true, true, 10, {});
    ASSERT_TRUE(Status().at("rollback_available").get<bool>());

    Tick(0, {80, 64});
    EXPECT_FALSE(Status().at("rollback_available").get<bool>());
    EXPECT_EQ(Status().at("retired_generations"), 1);
    auto request = Request("restore", "rollback");
    request["expected_active_revision"] = "one-revision";
    EXPECT_EQ(Call(request, {}).at("code"), "rollback");

    probe->completed_submission_serial = 10;
    Tick(0, {80, 64});
    EXPECT_EQ(Status().at("retired_generations"), 0);
    EXPECT_EQ(Status().at("active_revision"), "one-revision");
}

TEST_F(PipelineActivationTest, MemoryAndFrameBudgetsRejectBeforeAllocation)
{
    auto request = Request(); request["frame_budget"] = 121; EXPECT_EQ(Call(request).at("code"), "budget");
    request = Request(); request["memory_budget_bytes"] = 1;
    ASSERT_EQ(Call(request).at("status"), "queued"); Tick(); EXPECT_EQ(preparations, 0);
    EXPECT_EQ(Status("one").at("candidate").at("status"), "rejected");
}

TEST_F(PipelineActivationTest, ChangedShaderDependenciesCannotBorrowPreparedCatalog)
{
    auto artifact = Artifact("different"); auto document = std::make_shared<data::PipelineDocument>(*artifact->document);
    document->dependencies["shader"] = {"changed.glsl", "shader", "/dependencies/shader"}; artifact->document = document;
    EXPECT_EQ(Call(Request(), artifact).at("code"), "shader_epoch"); EXPECT_EQ(preparations, 0);
}

TEST_F(PipelineActivationTest, ShutdownCancelsPendingAndRejectsFurtherMutation)
{
    Call(Request()); controller.Shutdown();
    EXPECT_EQ(Status("one").at("candidate").at("status"), "cancelled");
    EXPECT_EQ(Call(Request("two")).at("code"), "renderer");
}

TEST_F(PipelineActivationTest, StatusRemainsAvailableDuringNativePreparation)
{
    Call(Request());
    controller.BeginFrame(active, backend, {64, 64}, 0, [&](auto, std::string &) {
        EXPECT_EQ(Status().at("preparing_candidate"), "one");
        EXPECT_EQ(Status("one").at("candidate").at("status"), "gpu_preparing");
        EXPECT_EQ(Call(Request("two")).at("code"), "busy");
        return std::make_unique<render::DeferredRenderer>();
    });
}

TEST_F(PipelineActivationTest, EnvironmentChangeBeforeSubmissionCannotPromote)
{
    Call(Request()); Tick();
    controller.CompleteFrame(active, true, true, 10, {}, 1);
    EXPECT_EQ(active.get(), original); EXPECT_EQ(Status().at("active_revision"), "initial");
    EXPECT_EQ(Status("one").at("candidate").at("status"), "superseded");
}

TEST_F(PipelineActivationTest, NativePreparationExceptionsPreserveLastGood)
{
    Call(Request());
    controller.BeginFrame(active, backend, {64, 64}, 0, [](auto, std::string &) -> std::unique_ptr<render::DeferredRenderer> {
        throw std::runtime_error("native preparation failed");
    });
    EXPECT_EQ(active.get(), original); EXPECT_EQ(Status("one").at("candidate").at("status"), "rejected");
}

TEST_F(PipelineActivationTest, RetirementIncludesTrialReadsOfTheAcceptedImage)
{
    Call(Request()); Tick(); controller.CompleteFrame(active, true, true, 10, {});
    auto next = Request("two"); next["expected_active_revision"] = "one-revision";
    ASSERT_EQ(Call(next).at("status"), "queued"); Tick();
    probe->completed_submission_serial = 9; Tick();
    EXPECT_EQ(Status().at("retired_generations"), 1);
    probe->completed_submission_serial = 10; Tick();
    EXPECT_EQ(Status().at("retired_generations"), 0);
}

TEST_F(PipelineActivationTest, LaterTrialFrameMustNotInheritEarlierGpuCompletion)
{
    Call(Request("one", "test")); Tick(); controller.CompleteFrame(active, true, true, 4, {});
    probe->completed_submission_serial = 4; Tick();
    ASSERT_EQ(Status("one").at("candidate").at("gpu_completed"), true);
    controller.CompleteFrame(active, true, true, 5, {});
    EXPECT_EQ(Status("one").at("candidate").at("gpu_completed"), false);
    EXPECT_EQ(Status("one").at("candidate").at("submission_serial"), 5);
}

TEST_F(PipelineActivationTest, StartupMustProduceAnAcceptedOutputBeforeTrialAdmission)
{
    render::PipelineActivation starting;
    starting.Initialize(7, Artifact("initial"));
    auto request = Request().dump();
    EXPECT_EQ(Json::parse(starting.Execute(request, Artifact("candidate"))).at("code"), "no_last_good_output");
    starting.CompleteFrame(active, false, true, 1, {});
    starting.CompleteFrame(active, true, false, 2, {});
    EXPECT_EQ(Json::parse(starting.Execute(request, Artifact("candidate"))).at("code"), "no_last_good_output");
    starting.CompleteFrame(active, true, true, 3, {});
    EXPECT_EQ(Json::parse(starting.Execute(request, Artifact("candidate"))).at("status"), "queued");
}

TEST_F(PipelineActivationTest, PipelineFragmentsAreCpuDependenciesRatherThanShaderReloads)
{
    auto artifact = Artifact("new-root"); auto document = std::make_shared<data::PipelineDocument>(*artifact->document);
    document->dependencies["$component.extra"] = {"extra.renderpipeline", "render_pipeline", "/components/extra"}; artifact->document = document;
    EXPECT_EQ(Call(Request(), artifact).at("status"), "queued");
}
