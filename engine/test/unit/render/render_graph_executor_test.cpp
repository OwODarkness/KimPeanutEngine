#include <gtest/gtest.h>

#include <array>
#include <optional>
#include <stdexcept>

#include "render/render_graph/render_graph_executor.h"
#include "render/renderer_frame_targets.h"
#include "../../support/fake_render_backend.h"

namespace
{
    using namespace kpengine::render;

    std::optional<CompiledRenderGraph> MakePlan()
    {
        RenderGraphBuilder builder;
        const GraphTextureHandle output = builder.CreateTexture("Output");
        RenderGraphPassDesc description{"Draw", RenderGraphPassCondition::Always, true, true};
        description.user_key = 0;
        const auto pass = builder.AddPass(description);
        const auto written = builder.WriteTexture(pass, output, RenderGraphUsage::ColorAttachment);
        EXPECT_TRUE(written.has_value());
        if (!written.has_value()) return std::nullopt;
        builder.ExportTexture(*written, "Output");
        const RenderGraphCompileResult result = builder.Compile();
        EXPECT_TRUE(result.Succeeded());
        return result.graph;
    }
}

TEST(RenderGraphExecutorTest, DelegatesOrderedExecutionAndFinalizationToCompiledFrame)
{
    const auto plan = MakePlan();
    ASSERT_TRUE(plan.has_value());
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(*plan));
    int recorded_passes = 0;
    ASSERT_TRUE(executor.ExecuteRenderer(
        [&recorded_passes](const CompiledRenderGraph::Pass &) {
            ++recorded_passes;
            return true;
        }));
    EXPECT_EQ(recorded_passes, 1);
    EXPECT_FALSE(executor.CanExecuteExternal());
    std::string error;
    EXPECT_TRUE(executor.Finalize(error)) << error;
    EXPECT_EQ(executor.GetOutcome(0), RenderGraphPassOutcome::Executed);
    executor.Abort();
    EXPECT_FALSE(executor.IsActive());
}

TEST(RenderGraphExecutorTest, AbortIsIdempotentAndDoesNotInventSuccessfulOutcomes)
{
    RenderGraphExecutor executor;
    executor.Abort();
    executor.Abort();
    EXPECT_FALSE(executor.IsActive());
    EXPECT_EQ(executor.GetOutcome(1), RenderGraphPassOutcome::NotInPlan);
    std::string error;
    EXPECT_FALSE(executor.Finalize(error));
    EXPECT_FALSE(error.empty());
}

TEST(RenderGraphExecutorTest, TypedFramesRejectUncheckedCursorAdapters)
{
    RenderGraphBuilder builder;
    builder.AddPass({"Terminal", RenderGraphPassCondition::Always, true, true,
        RenderGraphPassOwner::External, true});
    const auto plan = builder.Compile();
    ASSERT_TRUE(plan.Succeeded());
    auto probe = std::make_shared<kpengine::test::BackendProbe>();
    kpengine::test::FakeBackend backend(probe);
    RenderGraphBindings bindings;
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(*plan.graph, bindings, *backend.GetCommandRecorder()));
    EXPECT_FALSE(executor.ExecuteRenderer([](const CompiledRenderGraph::Pass &) { return true; }));
    EXPECT_TRUE(executor.ExecuteRenderer({}, [](const RenderGraphPassContext &) { return true; }));
    EXPECT_FALSE(executor.ExecuteExternal([] {}));
    EXPECT_TRUE(executor.ExecuteExternal([] {}, {}, {}));
    EXPECT_TRUE(executor.Finalize().Succeeded());
}

TEST(RenderGraphExecutorTest, IgnoredUndeclaredLookupFailsTypedPassRecording)
{
    RenderGraphBuilder builder;
    const GraphBufferHandle declared = builder.ImportBuffer("DeclaredInput");
    RenderGraphPassDesc description{"Draw", RenderGraphPassCondition::Always, true, true};
    description.user_key = 17;
    const auto pass = builder.AddPass(description);
    ASSERT_TRUE(builder.ReadBuffer(pass, declared, RenderGraphUsage::StorageRead));
    const auto plan = builder.Compile();
    ASSERT_TRUE(plan.Succeeded());

    auto probe = std::make_shared<kpengine::test::BackendProbe>();
    kpengine::test::FakeBackend backend(probe);
    RenderGraphBindings bindings;
    const std::array<kpengine::graphics::BufferHandle, 1> physical{{{91, 0}}};
    std::string binding_error;
    ASSERT_TRUE(bindings.AddBuffers(declared, RenderFrameResourceRole::SceneGeometry,
                                    physical, binding_error)) << binding_error;
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(*plan.graph, bindings, *backend.GetCommandRecorder()));
    int callback_count = 0;
    ASSERT_TRUE(executor.ExecuteRenderer(
        [](const CompiledRenderGraph::Pass &) { return RenderGraphPassDisposition::Record; },
        [&callback_count](const RenderGraphPassContext &context) {
            ++callback_count;
            (void)context.ResolveTexture(GraphTextureHandle{92, 0});
            return true;
        }));

    const RenderGraphExecutionResult result = executor.Finalize();
    EXPECT_EQ(callback_count, 1);
    EXPECT_EQ(executor.GetOutcome(17), RenderGraphPassOutcome::Failed);
    EXPECT_TRUE(result.finalized);
    EXPECT_FALSE(result.Succeeded());
    EXPECT_NE(result.diagnostic.find("violated graph bindings"), std::string::npos);
}

TEST(RenderGraphExecutorTest, ExternalTransitionFailureStaysFailedAfterDuplicateRejection)
{
    RenderGraphBuilder builder;
    const GraphTextureHandle imported = builder.ImportTexture("ImportedOutput");
    RenderGraphPassDesc description{"Present", RenderGraphPassCondition::Optional,
                                    true, true, RenderGraphPassOwner::External, true};
    description.user_key = 29;
    const auto pass = builder.AddPass(description);
    builder.ReadTexture(pass, imported, RenderGraphUsage::Sampled);
    const auto plan = builder.Compile();
    ASSERT_TRUE(plan.Succeeded());

    auto probe = std::make_shared<kpengine::test::BackendProbe>();
    kpengine::test::FakeBackend backend(probe);
    RenderGraphBindings bindings;
    RenderGraphExecutor executor;
    RendererFrameTargets targets;
    targets.Initialize(backend, 320, 200);
    std::string error;
    ASSERT_TRUE(bindings.AddTexture(imported, RenderFrameResourceRole::SceneColor,
        targets.GetTarget(RenderTargetName::SceneColor), error));
    ASSERT_TRUE(executor.BeginFrame(*plan.graph, bindings, *backend.GetCommandRecorder()));
    probe->fail_render_target_usage = true;
    ASSERT_TRUE(executor.ExecuteRenderer(
        {}, [](const RenderGraphPassContext &) { return true; }));

    int callback_count = 0;
    EXPECT_FALSE(executor.ExecuteExternal([&callback_count] { ++callback_count; }, {}, {}));
    EXPECT_FALSE(executor.ExecuteExternal([&callback_count] { ++callback_count; }, {}, {}));
    const RenderGraphExecutionResult result = executor.Finalize();

    EXPECT_EQ(callback_count, 0);
    EXPECT_EQ(executor.GetOutcome(29), RenderGraphPassOutcome::Failed);
    EXPECT_TRUE(result.finalized);
    EXPECT_FALSE(result.Succeeded());
    EXPECT_NE(result.diagnostic.find("External terminal transition failed"), std::string::npos);
    executor.Abort();
    targets.Cleanup();
}

TEST(RenderGraphExecutorTest, EndsAttachmentAndProfileBracketsWhenRecordingFails)
{
    using namespace kpengine;
    using namespace kpengine::render;

    auto probe = std::make_shared<test::BackendProbe>();
    test::FakeBackend backend(probe);
    RendererFrameTargets targets;
    targets.Initialize(backend, 320, 200);
    RenderTarget *const target = targets.GetTarget(RenderTargetName::SceneColor);
    ASSERT_NE(target, nullptr);

    RenderGraphBuilder builder;
    const GraphTextureHandle imported = builder.ImportTexture("SceneColor");
    RenderGraphPassDesc raster_desc{"Raster", RenderGraphPassCondition::Always, true, true};
    raster_desc.user_key = 37;
    auto pass = builder.AddPass(raster_desc);
    pass.Write(imported, RenderGraphUsage::ColorAttachment,
               RenderGraphAttachmentOp::Load,
               RenderGraphAttachmentScope::Colors(1u));
    const GraphTextureHandle written = builder.CurrentVersion(imported);
    const auto compilation = builder.Compile();
    ASSERT_TRUE(compilation.Succeeded());

    RenderGraphBindings bindings;
    std::string error;
    ASSERT_TRUE(bindings.AddTexture(written, RenderFrameResourceRole::SceneColor,
                                    target, error));
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(*compilation.graph, bindings,
                                    *backend.GetCommandRecorder()));
    int profile_begins = 0;
    int profile_ends = 0;
    ASSERT_TRUE(executor.ExecuteRenderer(
        [](const CompiledRenderGraph::Pass &) { return RenderGraphPassDisposition::Record; },
        [](const RenderGraphPassContext &) { return false; },
        [&profile_begins](uint64_t) { ++profile_begins; },
        [&profile_ends](uint64_t) { ++profile_ends; }));

    EXPECT_EQ(probe->render_target_begin_count, 1);
    EXPECT_EQ(probe->render_target_end_count, 1);
    EXPECT_EQ(profile_begins, 1);
    EXPECT_EQ(profile_ends, 1);
    EXPECT_EQ(executor.GetOutcome(37), RenderGraphPassOutcome::Failed);
    executor.Abort();
    targets.Cleanup();
}

TEST(RenderGraphExecutorTest, PartialTransientAcquisitionRollsBackExactlyOnce)
{
    using namespace kpengine;
    using namespace kpengine::render;

    RenderGraphBuilder builder;
    const GraphTextureHandle first = builder.CreateTexture("TransientA", 101u);
    const GraphTextureHandle second = builder.CreateTexture("TransientB", 102u);
    auto first_pass = builder.AddPass({"First", RenderGraphPassCondition::Always, true, true});
    first_pass.Write(first, RenderGraphUsage::ColorAttachment);
    auto second_pass = builder.AddPass({"Second", RenderGraphPassCondition::Always, true, true});
    second_pass.Write(second, RenderGraphUsage::ColorAttachment);
    ASSERT_TRUE(builder.ExportTexture(builder.CurrentVersion(first), "A"));
    ASSERT_TRUE(builder.ExportTexture(builder.CurrentVersion(second), "B"));
    const auto compilation = builder.Compile();
    ASSERT_TRUE(compilation.Succeeded());
    ASSERT_EQ(compilation.graph->Transients().size(), 2u);

    auto probe = std::make_shared<test::BackendProbe>();
    probe->fail_transient_acquire_after = 1;
    test::FakeBackend backend(probe);
    RenderGraphExecutor executor;
    graphics::RenderTargetDesc description{};
    description.width = 320;
    description.height = 200;
    std::string error;
    EXPECT_FALSE(executor.AcquireTransients(
        *compilation.graph, backend, {320, 200},
        [&description](uint64_t, graphics::Extent2D) { return description; }, error));
    EXPECT_FALSE(error.empty());
    EXPECT_EQ(probe->transient_acquire_count, 2);
    EXPECT_EQ(probe->transient_release_count, 1);
    EXPECT_EQ(probe->render_target_destroy_count, 0);
    executor.Abort();
    EXPECT_EQ(probe->transient_release_count, 1);
}

TEST(RenderGraphExecutorTest, DestructionReturnsSuccessfulBorrowedLeasesExactlyOnce)
{
    auto probe = std::make_shared<kpengine::test::BackendProbe>();
    kpengine::test::FakeBackend backend(probe);
    RenderGraphBuilder builder;
    const auto image = builder.CreateTexture("Transient", 101u);
    builder.AddPass({"Write", RenderGraphPassCondition::Always, true, true})
        .Write(image, RenderGraphUsage::ColorAttachment);
    const auto plan = builder.Compile();
    ASSERT_TRUE(plan.Succeeded());
    {
        RenderGraphExecutor executor;
        std::string error;
        EXPECT_TRUE(executor.AcquireTransients(*plan.graph, backend, {320, 200},
            [](uint64_t, kpengine::graphics::Extent2D extent) {
                return RendererFrameTargets::DescribeSceneHdr(extent.width, extent.height);
            }, error)) << error;
        ASSERT_NE(executor.ResolveTransient(101u), nullptr);
    }
    EXPECT_EQ(probe->transient_acquire_count, 1);
    EXPECT_EQ(probe->transient_release_count, 1);
    EXPECT_EQ(probe->render_target_destroy_count, 0);
}

TEST(RenderGraphExecutorTest, ReusedOutputDoesNotOpenOrClearAttachments)
{
    const auto plan = MakePlan();
    ASSERT_TRUE(plan);
    auto probe = std::make_shared<kpengine::test::BackendProbe>();
    kpengine::test::FakeBackend backend(probe);
    RendererFrameTargets targets;
    targets.Initialize(backend, 320, 200);
    RenderGraphBindings bindings;
    std::string error;
    ASSERT_TRUE(bindings.AddTexture(plan->Passes()[0].uses[0].handle,
        RenderFrameResourceRole::SceneColor, targets.GetTarget(RenderTargetName::SceneColor), error));
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(*plan, bindings, *backend.GetCommandRecorder()));
    bool recorded = false;
    ASSERT_TRUE(executor.ExecuteRenderer([](const auto &) { return RenderGraphPassDisposition::ReusePreviousOutput; },
        [&](const auto &) { recorded = true; return true; }));
    EXPECT_FALSE(recorded);
    EXPECT_EQ(probe->render_target_begin_count, 0);
    EXPECT_TRUE(probe->target_usage_requirements.empty());
    EXPECT_EQ(executor.GetOutcome(0), RenderGraphPassOutcome::Reused);
    EXPECT_TRUE(executor.Finalize().Succeeded());
    executor.Abort();
    targets.Cleanup();
}

TEST(RenderGraphExecutorTest, IgnoredNativeBindingRejectionFailsThePass)
{
    RenderGraphBuilder builder;
    auto pass = builder.AddPass({"Draw", RenderGraphPassCondition::Always, true, true});
    const auto plan = builder.Compile();
    ASSERT_TRUE(plan.Succeeded());
    auto probe = std::make_shared<kpengine::test::BackendProbe>();
    probe->fail_pipeline_binding = true;
    kpengine::test::FakeBackend backend(probe);
    RenderGraphBindings bindings;
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(*plan.graph, bindings, *backend.GetCommandRecorder()));
    ASSERT_TRUE(executor.ExecuteRenderer({}, [](const RenderGraphPassContext &context) {
        (void)context.GetRecorder().BindPipeline({9, 1});
        return true;
    }));
    const auto result = executor.Finalize();
    EXPECT_FALSE(result.Succeeded());
    EXPECT_TRUE(result.required_pass_failed);
    EXPECT_EQ(result.pass_outcomes[0].second, RenderGraphPassOutcome::Failed);
    EXPECT_FALSE(result.diagnostic.empty());
}

TEST(RenderGraphExecutorTest, CallbackCannotOwnGraphAttachmentOrTransitionBrackets)
{
    RenderGraphBuilder builder;
    builder.AddPass({"Draw", RenderGraphPassCondition::Always, true, true});
    const auto plan = builder.Compile();
    ASSERT_TRUE(plan.Succeeded());
    auto probe = std::make_shared<kpengine::test::BackendProbe>();
    kpengine::test::FakeBackend backend(probe);
    RenderGraphBindings bindings;
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(*plan.graph, bindings, *backend.GetCommandRecorder()));
    ASSERT_TRUE(executor.ExecuteRenderer({}, [](const RenderGraphPassContext &context) {
        (void)context.GetRecorder().BeginRenderTarget({9, 1});
        (void)context.GetRecorder().RequireBufferUsage({7, 1}, kpengine::graphics::ResourceUsage::StorageWrite);
        return true;
    }));
    EXPECT_FALSE(executor.Finalize().Succeeded());
    EXPECT_EQ(probe->render_target_begin_count, 0);
    EXPECT_TRUE(probe->buffer_usage_requirements.empty());
}

TEST(RenderGraphExecutorTest, DescriptorCannotSampleAnUndeclaredAttachment)
{
    using namespace kpengine;
    auto probe = std::make_shared<test::BackendProbe>();
    test::FakeBackend backend(probe);
    RendererFrameTargets targets;
    targets.Initialize(backend, 320, 200);
    auto *target = targets.GetTarget(RenderTargetName::GBuffer);
    RenderGraphBuilder builder;
    const auto imported = builder.ImportTexture("GBuffer");
    builder.AddPass({"ReadAlbedo", RenderGraphPassCondition::Always, true, true})
        .Read(imported, RenderGraphUsage::Sampled, RenderGraphAttachmentScope::Colors(1));
    const auto plan = builder.Compile();
    ASSERT_TRUE(plan.Succeeded());
    const graphics::ResourceBindingSetDesc description{0, {
        graphics::SampledTextureBinding{0, 0, target->GetColorAttachmentTexture(1), {3, 1}}}};
    const auto descriptor = backend.CreateResourceBindingSet({1, 1}, description);
    RenderGraphBindings bindings;
    std::string error;
    ASSERT_TRUE(bindings.AddTexture(imported, RenderFrameResourceRole::GBuffer, target, error));
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(*plan.graph, bindings, *backend.GetCommandRecorder()));
    ASSERT_TRUE(executor.ExecuteRenderer({}, [&](const RenderGraphPassContext &context) {
        (void)context.GetRecorder().BindResourceBindings({1, 1}, descriptor);
        return true;
    }));
    EXPECT_FALSE(executor.Finalize().Succeeded());
    executor.Abort();
    targets.Cleanup();
}

TEST(RenderGraphExecutorTest, ExceptionClosesBracketsAndBlocksRequiredConsumer)
{
    auto probe = std::make_shared<kpengine::test::BackendProbe>();
    kpengine::test::FakeBackend backend(probe);
    RendererFrameTargets targets;
    targets.Initialize(backend, 320, 200);
    RenderGraphBuilder builder;
    const auto image = builder.CreateTexture("Image");
    const auto producer = builder.AddPass({"Throw", RenderGraphPassCondition::Always, true, true});
    const auto written = builder.WriteTexture(producer, image, RenderGraphUsage::ColorAttachment);
    ASSERT_TRUE(written);
    builder.AddPass({"Consume", RenderGraphPassCondition::Always, true, true})
        .Read(*written, RenderGraphUsage::Sampled);
    const auto plan = builder.Compile();
    ASSERT_TRUE(plan.Succeeded());
    RenderGraphBindings bindings;
    std::string error;
    ASSERT_TRUE(bindings.AddTexture(*written, RenderFrameResourceRole::SceneColor,
        targets.GetTarget(RenderTargetName::SceneColor), error));
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(*plan.graph, bindings, *backend.GetCommandRecorder()));
    int begins = 0;
    int ends = 0;
    int callbacks = 0;
    ASSERT_TRUE(executor.ExecuteRenderer({}, [&](const RenderGraphPassContext &) -> bool {
        ++callbacks;
        throw std::runtime_error("injected recording exception");
    }, [&](uint64_t) { ++begins; }, [&](uint64_t) { ++ends; }));
    const auto result = executor.Finalize();
    EXPECT_FALSE(result.Succeeded());
    EXPECT_EQ(callbacks, 1);
    EXPECT_EQ(begins, ends);
    EXPECT_EQ(probe->render_target_begin_count, probe->render_target_end_count);
    ASSERT_EQ(result.pass_outcomes.size(), 2u);
    EXPECT_EQ(result.pass_outcomes[0].second, RenderGraphPassOutcome::Failed);
    EXPECT_EQ(result.pass_outcomes[1].second, RenderGraphPassOutcome::SkippedDependency);
    EXPECT_NE(result.diagnostic.find("injected recording exception"), std::string::npos);
    executor.Abort();
    targets.Cleanup();
}

TEST(RenderGraphExecutorTest, StorageImageReadIntentAllowsHistoryAndRejectsWrites)
{
    using namespace kpengine;
    auto probe = std::make_shared<test::BackendProbe>();
    test::FakeBackend backend(probe);
    RendererFrameTargets targets;
    targets.Initialize(backend, 320, 200);
    auto *target = targets.GetTarget(RenderTargetName::SceneColor);
    RenderGraphBuilder builder;
    const auto history = builder.ImportTexture("History");
    builder.AddPass({"ReadHistory", RenderGraphPassCondition::Always, true, true})
        .Read(history, RenderGraphUsage::StorageRead);
    const auto plan = builder.Compile();
    ASSERT_TRUE(plan.Succeeded());
    RenderGraphBindings bindings;
    std::string error;
    ASSERT_TRUE(bindings.AddTexture(history, RenderFrameResourceRole::PathTraceHistory, target, error));
    const graphics::DescriptorSetHandle descriptor{91, 1};
    for (auto access : {graphics::StorageBindingAccess::ReadOnly, graphics::StorageBindingAccess::WriteOnly,
                        graphics::StorageBindingAccess::ReadWrite})
    {
        probe->ray_binding_descriptions[descriptor] = {0, {
            graphics::RayTracingStorageTextureBinding{0, 35, target->GetColorAttachmentTexture(0), access}}};
        RenderGraphExecutor executor;
        ASSERT_TRUE(executor.BeginFrame(*plan.graph, bindings, *backend.GetCommandRecorder()));
        ASSERT_TRUE(executor.ExecuteRenderer({}, [&](const RenderGraphPassContext &context) {
            (void)context.GetRecorder().BindRayTracingResourceBindings(descriptor);
            (void)context.GetRecorder().DispatchRays({{1, 1}, descriptor, 320, 200, 1});
            return true;
        }));
        EXPECT_EQ(executor.Finalize().Succeeded(), access == graphics::StorageBindingAccess::ReadOnly);
    }
    targets.Cleanup();
}

TEST(RenderGraphExecutorTest, ReadOnlyStorageBindingRespectsDeclaredBufferAccess)
{
    using namespace kpengine;
    for (const bool declared_read : {false, true})
    {
        RenderGraphBuilder builder;
        const auto buffer = builder.ImportBuffer("LightLists");
        auto pass = builder.AddPass({"Lighting", RenderGraphPassCondition::Always, true, true});
        if (declared_read) pass.Read(buffer, RenderGraphUsage::StorageRead, RenderGraphStage::FragmentShader);
        builder.AddPass({"DeclaredReader", RenderGraphPassCondition::Always, true, true})
            .Read(buffer, RenderGraphUsage::StorageRead, RenderGraphStage::FragmentShader);
        const auto plan = builder.Compile();
        ASSERT_TRUE(plan.Succeeded());
        auto probe = std::make_shared<test::BackendProbe>();
        test::FakeBackend backend(probe);
        const graphics::BufferHandle physical{91, 1};
        const auto descriptor = backend.CreateResourceBindingSet({1, 1}, {0, {
            graphics::StorageBufferBinding{0, 4, physical, 0, 1024}}});
        RenderGraphBindings bindings;
        const std::array<graphics::BufferHandle, 1> group{physical};
        std::string error;
        ASSERT_TRUE(bindings.AddBuffers(buffer, RenderFrameResourceRole::SceneGeometry, group, error));
        RenderGraphExecutor executor;
        ASSERT_TRUE(executor.BeginFrame(*plan.graph, bindings, *backend.GetCommandRecorder()));
        ASSERT_TRUE(executor.ExecuteRenderer({}, [&](const RenderGraphPassContext &context) {
            (void)context.GetRecorder().BindResourceBindings({1, 1}, descriptor);
            return true;
        }));
        EXPECT_EQ(executor.Finalize().Succeeded(), declared_read);
    }
}

TEST(RenderGraphExecutorTest, ComputeIndirectChecksProvenanceAndSuppressesConsumersAfterRejection)
{
    using namespace kpengine;
    for (const int failure : {0, 1, 2, 3, 4})
    {
        RenderGraphBuilder builder;
        const auto buffer = builder.CreateBuffer("Arguments");
        RenderGraphPassDesc producer{"Producer"}; producer.user_key = 1;
        auto write = builder.AddPass(producer);
        write.Write(buffer, RenderGraphUsage::StorageWrite, {},
            failure == 3 ? RenderGraphStage::FragmentShader : RenderGraphStage::ComputeShader);
        RenderGraphPassDesc consumer{"Consumer", RenderGraphPassCondition::Always, true, true}; consumer.user_key = 2;
        auto read = builder.AddPass(consumer);
        read.Read(buffer, failure == 2 ? RenderGraphUsage::StorageRead : RenderGraphUsage::IndirectArguments,
            failure == 2 ? RenderGraphStage::ComputeShader : RenderGraphStage::DrawIndirect);
        const auto plan = builder.Compile(); ASSERT_TRUE(plan.Succeeded());
        auto probe = std::make_shared<test::BackendProbe>(); probe->compute_supported = true;
        test::FakeBackend backend(probe);
        const graphics::BufferHandle physical{91,1};
        const auto descriptor = backend.CreateResourceBindingSet({1,1}, {0, {
            graphics::StorageBufferBinding{0,0,physical,0,80,graphics::StorageBindingAccess::WriteOnly}}});
        RenderGraphBindings bindings; std::string error;
        ASSERT_TRUE(bindings.AddBuffers(builder.CurrentVersion(buffer), RenderFrameResourceRole::SceneGeometry,
            std::span(&physical,1), error)) << error;
        RenderGraphExecutor executor;
        ASSERT_TRUE(executor.BeginFrame(*plan.graph, bindings, *backend.GetCommandRecorder()));
        ASSERT_TRUE(executor.ExecuteRenderer([&](const auto &pass) {
            return failure == 4 && pass.user_key == 1 ? RenderGraphPassDisposition::Fail : RenderGraphPassDisposition::Record;
        }, [&](const RenderGraphPassContext &context) {
            auto &recorder = context.GetRecorder();
            if (context.GetPass().user_key == 1)
            {
                recorder.BindComputePipeline({1,1});
                recorder.BindResourceBindings({1,1}, failure == 1 ? graphics::DescriptorSetHandle{} : descriptor);
                recorder.DispatchCompute({1,1,1});
            }
            else recorder.DispatchComputeIndirect(physical,0);
            return true;
        }));
        EXPECT_EQ(executor.Finalize().Succeeded(), failure == 0);
        EXPECT_EQ(probe->indirect_dispatch_count, failure == 0 ? 1 : 0);
        if (failure == 1 || failure == 3 || failure == 4)
            EXPECT_EQ(executor.GetOutcome(2), RenderGraphPassOutcome::SkippedDependency);
        if (failure == 1 || failure == 3) EXPECT_EQ(probe->compute_dispatch_count, 0);
    }
}

TEST(RenderGraphExecutorTest, PreservingMrtLoadUsesOneWholeTargetAndNeverSamplesItsPredecessor)
{
    using namespace kpengine;
    auto probe = std::make_shared<test::BackendProbe>();
    test::FakeBackend backend(probe);
    RendererFrameTargets targets; targets.Initialize(backend, 320, 200);
    auto *target = targets.GetTarget(RenderTargetName::GBuffer);
    ASSERT_GT(target->GetColorAttachmentCount(), 1u);
    RenderGraphBuilder builder;
    const auto root = builder.CreateTexture("RawMrt");
    auto gather = builder.AddPass({"Gather", RenderGraphPassCondition::Always, true, true});
    const auto first = builder.WriteTexture(gather, root, RenderGraphUsage::ColorAttachment);
    ASSERT_TRUE(first);
    auto fallback = builder.AddPass({"MaskedFallback", RenderGraphPassCondition::Always, true, true});
    const auto second = builder.WriteTexture(fallback, *first, RenderGraphUsage::ColorAttachment, RenderGraphAttachmentOp::Load);
    ASSERT_TRUE(second); builder.ExportTexture(*second, "Result");
    const auto plan = builder.Compile(); ASSERT_TRUE(plan.Succeeded());
    RenderGraphBindings bindings; std::string error;
    ASSERT_TRUE(bindings.AddTexture(*first, RenderFrameResourceRole::SsgiRaw, target, error));
    ASSERT_TRUE(bindings.AddTexture(*second, RenderFrameResourceRole::SsgiRaw, target, error));
    ASSERT_TRUE(bindings.Validate(*plan.graph, error)) << error;
    RenderGraphExecutor executor;
    ASSERT_TRUE(executor.BeginFrame(*plan.graph, bindings, *backend.GetCommandRecorder()));
    ASSERT_TRUE(executor.ExecuteRenderer({}, [](const RenderGraphPassContext &) { return true; }));
    EXPECT_TRUE(executor.Finalize().Succeeded());
    ASSERT_EQ(probe->color_load_overrides.size(), 1u);
    EXPECT_EQ(probe->color_load_overrides[0].second, graphics::RenderTargetLoadOp::Load);
    targets.Cleanup();
}

TEST(RenderGraphExecutorTest, PhysicalLookupPreservesKindsGraphsVersionsAndCopies)
{
    RenderGraphBindings bindings;
    std::string error;
    const GraphBufferHandle first{17, 3, 0}, next{17, 3, 1};
    const std::array<kpengine::graphics::BufferHandle, 1> buffers{{{11, 1}}};
    ASSERT_TRUE(bindings.AddBuffers(first, RenderFrameResourceRole::ClusterQueueA, buffers, error));
    ASSERT_TRUE(bindings.AddBuffers(next, RenderFrameResourceRole::ClusterQueueA, buffers, error));
    EXPECT_FALSE(bindings.AddBuffers(first, RenderFrameResourceRole::ClusterQueueA, buffers, error));
    EXPECT_EQ(bindings.ResolveBuffers(next).front(), buffers.front());
    EXPECT_TRUE(bindings.ResolveBuffers({17, 3, 2}).empty());
    EXPECT_TRUE(bindings.ResolveBuffers({18, 3, 0}).empty());
    EXPECT_TRUE(bindings.ResolveAccelerationStructures({17, 3, 0}).empty());
    auto copy = bindings;
    bindings.Clear();
    EXPECT_TRUE(bindings.ResolveBuffers(first).empty());
    EXPECT_EQ(copy.ResolveBuffers(first).front(), buffers.front());
}
