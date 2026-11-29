#include "render/render_graph/render_graph_observation.h"
#include <gtest/gtest.h>

#include "render/render_profile.h"
#include "render/render_shader_data.h"

TEST(RenderProfileWindow, DiscoversGraphInstancesDeduplicatesDelayedFramesAndSeparatesDefinitions)
{
    using namespace kpengine::render;
    auto original_catalog = std::make_shared<RenderGraphObservationCatalog>();
    original_catalog->definition_hash = "original";
    original_catalog->passes.resize(1);
    original_catalog->passes[0].instance_id = "new";
    auto frame = std::make_shared<RenderGraphObservationFrame>();
    frame->catalog = original_catalog;
    frame->cpu_frame = 7;
    frame->gpu_complete = true;
    frame->gpu_scope_sum_ms = 2;
    frame->passes.resize(1);
    frame->passes[0].gpu_time_ms = 2;
    RenderProfileSnapshot snapshot;
    snapshot.graph = frame;
    RenderProfileWindow window(0, 4);
    window.Observe(snapshot);
    window.Observe(snapshot);
    auto summary = window.GetSummary();
    ASSERT_EQ(summary.graph_passes.size(), 1U);
    EXPECT_EQ(summary.graph_passes[0].instance_id, "new");
    EXPECT_EQ(summary.graph_passes[0].gpu_samples, 1U);
    EXPECT_EQ(summary.graph_gpu_frames, 1U);
    auto changed = std::make_shared<RenderGraphObservationFrame>(*frame);
    auto catalog = std::make_shared<RenderGraphObservationCatalog>(*frame->catalog);
    catalog->definition_hash = "changed";
    catalog->passes[0].instance_id = "new/second";
    changed->catalog = catalog;
    changed->cpu_frame = 8;
    snapshot.graph = changed;
    window.Observe(snapshot);
    summary = window.GetSummary();
    EXPECT_EQ(summary.samples_collected, 1U);
    ASSERT_EQ(summary.graph_passes.size(), 1U);
    EXPECT_EQ(summary.graph_passes[0].instance_id, "new/second");
}

TEST(RenderProfileWindow, UnavailableGpuFrameDoesNotAdvanceTheGpuSampleWindow)
{
    using namespace kpengine::render;
    auto catalog = std::make_shared<RenderGraphObservationCatalog>();
    catalog->definition_hash = "same";
    catalog->passes.resize(1);
    catalog->passes[0].instance_id = "pass";
    auto frame = std::make_shared<RenderGraphObservationFrame>();
    frame->catalog = catalog;
    frame->passes.resize(1);
    frame->cpu_frame = 10;
    frame->gpu_complete = true;
    frame->gpu_coverage = "query_ring_busy";
    RenderProfileSnapshot snapshot;
    snapshot.graph = frame;
    RenderProfileWindow window(0, 4);
    window.Observe(snapshot);
    EXPECT_EQ(window.GetSummary().graph_gpu_frames, 0U);
    auto completed = std::make_shared<RenderGraphObservationFrame>(*frame);
    completed->cpu_frame = 9;
    completed->passes[0].gpu_time_ms = 1;
    completed->gpu_scope_sum_ms = 1;
    completed->gpu_coverage = "complete";
    snapshot.graph = completed;
    window.Observe(snapshot);
    EXPECT_EQ(window.GetSummary().graph_gpu_frames, 1U);
    auto resized = std::make_shared<RenderGraphObservationFrame>(*completed);
    resized->cpu_frame = 11;
    resized->viewport_width = 100;
    snapshot.graph = resized;
    window.Observe(snapshot);
    EXPECT_EQ(window.GetSummary().samples_collected, 1U);
    EXPECT_EQ(window.GetSummary().graph_definition_hash, "same");
}

TEST(RenderProfileTextureFootprint, AggregatesMeasuredAndUnknownOwners)
{
    using namespace kpengine::render;
    RenderProfileSnapshot profile;
    RecordRasterTextureFootprints(profile, {12, 16}, {32, 40}, {2, 4});
    EXPECT_EQ(profile.r7_active_texture_payload_bytes, 46U);
    ASSERT_TRUE(profile.r7_active_texture_allocation_bytes);
    EXPECT_EQ(*profile.r7_active_texture_allocation_bytes, 60U);
    RecordRasterTextureFootprints(profile, {12, 16}, {32, std::nullopt}, {});
    EXPECT_EQ(profile.r7_active_texture_payload_bytes, 44U);
    EXPECT_FALSE(profile.r7_active_texture_allocation_bytes);
}

TEST(RenderShaderDataAbi, PreservesUniformBlockSizesOffsetsAndAlignment)
{
    using kpengine::render::CameraData;
    using kpengine::render::PerObjectData;
    using kpengine::render::PerPassData;

    EXPECT_EQ(sizeof(CameraData), 128u);
    EXPECT_EQ(alignof(CameraData), 16u);
    EXPECT_EQ(offsetof(CameraData, view), 0u);
    EXPECT_EQ(offsetof(CameraData, proj), 64u);
    EXPECT_EQ(sizeof(PerPassData), 288u);
    EXPECT_EQ(alignof(PerPassData), 16u);
    EXPECT_EQ(offsetof(PerPassData, camera_data), 0u);
    EXPECT_EQ(sizeof(PerObjectData), 160u);
    EXPECT_EQ(offsetof(PerObjectData, model), 0u);
    EXPECT_EQ(offsetof(PerObjectData, previous_submitted_model), 64u);
    EXPECT_EQ(offsetof(PerObjectData, temporal_state), 128u);
    EXPECT_EQ(offsetof(PerObjectData, temporal_identity), 144u);
}

TEST(RenderProfileScenario, SponzaBaselineIsStable)
{
    const kpengine::render::RenderProfileScenario scenario =
        kpengine::render::GetSponzaProfileScenario();

    EXPECT_STREQ(scenario.name, "sponza-stage-0");
    EXPECT_STREQ(scenario.startup_level, "level/sponza.level");
    EXPECT_STREQ(scenario.camera_id, "main_camera");
    EXPECT_STREQ(scenario.build_type, "Debug");
    EXPECT_EQ(scenario.graphics_api, kpengine::GraphicsAPIType::GRAPHICS_API_VULKAN);
    EXPECT_EQ(scenario.viewport_width, 1920U);
    EXPECT_EQ(scenario.viewport_height, 1080U);
    EXPECT_EQ(scenario.warmup_frames, 120U);
    EXPECT_EQ(scenario.sample_frames, 300U);
}

TEST(RenderProfileSnapshot, StartsWithNoMeasurements)
{
    const kpengine::render::RenderProfileSnapshot snapshot{};

    EXPECT_EQ(snapshot.draw_calls, 0U);
    EXPECT_EQ(snapshot.sections, 0U);
    EXPECT_EQ(snapshot.descriptor_sets_created, 0U);
    EXPECT_EQ(snapshot.descriptor_pools_created, 0U);
    EXPECT_EQ(snapshot.descriptor_searches, 0U);
    EXPECT_EQ(snapshot.descriptor_allocations, 0U);
    EXPECT_EQ(snapshot.descriptor_updates, 0U);
    EXPECT_EQ(snapshot.pipeline_bind_requests, 0U);
    EXPECT_EQ(snapshot.native_draw_calls, 0U);
    EXPECT_EQ(snapshot.textures.dependency_count, 0U);
    EXPECT_EQ(snapshot.passes.size(),
              static_cast<size_t>(kpengine::render::RenderProfilePass::Count));
    for (const auto &pass : snapshot.passes)
    {
        EXPECT_DOUBLE_EQ(pass.cpu_time_ms, 0.0);
        EXPECT_FALSE(pass.gpu_time_ms.has_value());
    }
}

TEST(RenderProfileWindow, IgnoresWarmupAndComputesPercentiles)
{
    kpengine::render::RenderProfileWindow window(2, 3);
    kpengine::render::RenderProfileSnapshot snapshot{};

    snapshot.cpu_total_ms = 1.0;
    window.Observe(snapshot);
    window.Observe(snapshot);
    snapshot.cpu_total_ms = 10.0;
    window.Observe(snapshot);
    snapshot.cpu_total_ms = 20.0;
    window.Observe(snapshot);
    snapshot.cpu_total_ms = 30.0;
    window.Observe(snapshot);

    const auto summary = window.GetSummary();
    EXPECT_TRUE(summary.complete);
    EXPECT_EQ(summary.warmup_frames_completed, 2U);
    EXPECT_EQ(summary.samples_collected, 3U);
    EXPECT_DOUBLE_EQ(summary.cpu_total_p50_ms, 20.0);
    EXPECT_DOUBLE_EQ(summary.cpu_total_p95_ms, 29.0);
}

TEST(RenderProfileWindow, ComputesCpuSubphasePercentiles)
{
    kpengine::render::RenderProfileWindow window(0, 3);
    kpengine::render::RenderProfileSnapshot snapshot{};
    snapshot.cpu_section_packet_build_ms = 1.0;
    window.Observe(snapshot);
    snapshot.cpu_section_packet_build_ms = 2.0;
    window.Observe(snapshot);
    snapshot.cpu_section_packet_build_ms = 3.0;
    window.Observe(snapshot);

    const auto &summary = window.GetSummary();
    const auto &section_summary = summary.cpu_subphases[
        static_cast<size_t>(kpengine::render::RenderProfileCpuSubphase::SectionPacketBuild)];
    ASSERT_TRUE(section_summary.cpu_p50_ms.has_value());
    ASSERT_TRUE(section_summary.cpu_p95_ms.has_value());
    EXPECT_DOUBLE_EQ(*section_summary.cpu_p50_ms, 2.0);
    EXPECT_DOUBLE_EQ(*section_summary.cpu_p95_ms, 2.9);
}
