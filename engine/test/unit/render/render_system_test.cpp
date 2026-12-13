#include "../../support/production_pipeline_fixture.h"
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "asset/asset_manager.h"
#include "asset/shader.h"
#include "asset/shader_program.h"
#include "asset/texture.h"
#include "data/texture.h"
#include "graphics/backend/common/command_recorder.h"
#include "graphics/backend/common/render_backend.h"
#include "log/log_system.h"
#include "resource/resource_pipeline.h"
#include "render/deferred_renderer.h"
#include "render/render_resource_resolver.h"
#include "render/render_system.h"
#include "render/render_shader_data.h"
#include "render/render_submission_executor.h"
#include "render/prepared_render_asset_catalog.h"
#include "render/passes/capture_view_pass.h"
#include "render/passes/scene_draw_recorder.h"
#include "render/passes/fullscreen_pass_resources.h"
#include "render/passes/transparent_pass.h"
#include "render/particle_source.h"
#include "render/passes/particle_pass.h"
#include "render/passes/water_tank_pass.h"
#include "render/path_trace_history_signature.h"
#include "render/path_trace_history_progress.h"
#include "render/path_trace_adaptive_spp.h"
#include "render/path_trace_settings.h"
#include "render/render_frame_mode.h"
#include "render/ray_tracing_scene_signature.h"
#include "support/fake_render_backend.h"

namespace
{
    using namespace kpengine;
    using namespace kpengine::test;

    TEST(GraphicsGpuProfileRegistration, AcceptsUniqueStableIdsAndPreservesOrder)
    {
        const auto probe = std::make_shared<BackendProbe>();
        FakeBackend backend{probe};
        const std::array<uint32_t, 3> ids{0x4b504501u, 0x4b504502u, 0x4b504503u};

        ASSERT_TRUE(backend.ConfigureGpuProfilePasses(ids));
        const auto configured = backend.GetConfiguredGpuProfilePasses();
        ASSERT_EQ(configured.size(), ids.size());
        EXPECT_TRUE(std::equal(configured.begin(), configured.end(), ids.begin()));
    }

    TEST(GraphicsGpuProfileRegistration, RejectsDuplicateIdsWithoutChangingRegistration)
    {
        const auto probe = std::make_shared<BackendProbe>();
        FakeBackend backend{probe};
        const std::array<uint32_t, 2> valid_ids{0x4b504511u, 0x4b504512u};
        const std::array<uint32_t, 2> duplicate_ids{0x4b504521u, 0x4b504521u};

        ASSERT_TRUE(backend.ConfigureGpuProfilePasses(valid_ids));
        EXPECT_FALSE(backend.ConfigureGpuProfilePasses(duplicate_ids));
        const auto configured = backend.GetConfiguredGpuProfilePasses();
        ASSERT_EQ(configured.size(), valid_ids.size());
        EXPECT_TRUE(std::equal(configured.begin(), configured.end(), valid_ids.begin()));
    }

    TEST(GraphicsGpuProfileRegistration, RejectsOverCapacityAndPostInitializationChanges)
    {
        const auto probe = std::make_shared<BackendProbe>();
        FakeBackend backend{probe};
        std::array<uint32_t, graphics::kMaxGpuProfilePasses + 1> too_many_ids{};
        for (size_t index = 0; index < too_many_ids.size(); ++index)
        {
            too_many_ids[index] = static_cast<uint32_t>(0x4b505000u + index);
        }
        EXPECT_FALSE(backend.ConfigureGpuProfilePasses(too_many_ids));
        EXPECT_TRUE(backend.GetConfiguredGpuProfilePasses().empty());

        const std::array<uint32_t, 1> configured_id{0x4b504531u};
        ASSERT_TRUE(backend.ConfigureGpuProfilePasses(configured_id));
        backend.FinalizeProfileConfigurationForTest();
        const std::array<uint32_t, 1> late_id{0x4b504532u};
        EXPECT_FALSE(backend.ConfigureGpuProfilePasses(late_id));
        EXPECT_EQ(backend.GetConfiguredGpuProfilePasses().front(), configured_id.front());
    }

    TEST(RenderGpuProfileIds, CanonicalIdsAreStableAndResolveToTheirPass)
    {
        for (size_t index = 0; index < static_cast<size_t>(render::RenderProfilePass::Count); ++index)
        {
            const auto pass = static_cast<render::RenderProfilePass>(index);
            const uint32_t id = render::GetRenderGpuProfilePassId(pass);
            EXPECT_NE(id, 0u);
            EXPECT_EQ(render::GetRenderProfilePassIndex(id), index);
        }
        EXPECT_EQ(render::GetRenderProfilePassIndex(0u),
                  static_cast<size_t>(render::RenderProfilePass::Count));
    }

    TEST(RayTracingSceneSignatureTest, TracksGeometryResourcesAndTopology)
    {
        std::array<graphics::RayTracingGeometryDesc, 1> geometries{};
        geometries[0].vertex_buffer = {3, 1};
        geometries[0].vertex_offset = 16;
        geometries[0].vertex_stride = 32;
        geometries[0].vertex_count = 12;
        geometries[0].index_buffer = {4, 1};
        geometries[0].index_offset = 8;
        geometries[0].index_count = 36;
        const uint64_t baseline = render::detail::RayTracingGeometrySignature(geometries);

        auto changed = geometries;
        changed[0].vertex_buffer.generation++;
        EXPECT_NE(render::detail::RayTracingGeometrySignature(changed), baseline);
        changed = geometries;
        changed[0].index_offset++;
        EXPECT_NE(render::detail::RayTracingGeometrySignature(changed), baseline);
        changed = geometries;
        changed[0].index_count += 3;
        EXPECT_NE(render::detail::RayTracingGeometrySignature(changed), baseline);
        EXPECT_NE(render::detail::RayTracingGeometrySignature(
                      std::span<const graphics::RayTracingGeometryDesc>{}),
                  baseline);
    }

    TEST(RayTracingSectionSelectionTest, MixedMeshKeepsOriginalMaterialSectionOrder)
    {
        using render::MaterialDrawClass;
        const std::array<std::optional<MaterialDrawClass>, 4> classes{
            MaterialDrawClass::Opaque, MaterialDrawClass::AlphaBlend,
            std::nullopt, MaterialDrawClass::Opaque};
        const auto key = render::detail::MakeOpaqueRayTracingSectionKey({3, 1}, classes);
        EXPECT_EQ(key.section_indices, (std::vector<uint32_t>{0, 3}));
        const std::array<uint32_t, 4> material_slots{8, 9, 10, 11};
        EXPECT_EQ(material_slots[key.section_indices[1]], 11U);
    }

    TEST(RayTracingSectionSelectionTest, SameMeshWithDifferentOverridesDoesNotShareBlas)
    {
        using render::MaterialDrawClass;
        const std::array<std::optional<MaterialDrawClass>, 2> opaque{
            MaterialDrawClass::Opaque, MaterialDrawClass::Opaque};
        const std::array<std::optional<MaterialDrawClass>, 2> mixed{
            MaterialDrawClass::AlphaBlend, MaterialDrawClass::Opaque};
        const auto full = render::detail::MakeOpaqueRayTracingSectionKey({3, 1}, opaque);
        const auto subset = render::detail::MakeOpaqueRayTracingSectionKey({3, 1}, mixed);
        std::unordered_map<render::detail::RayTracingSectionKey, int,
                           render::detail::RayTracingSectionKeyHash> cache;
        cache[full] = 1;
        cache[subset] = 2;
        EXPECT_EQ(cache.size(), 2U);
        EXPECT_EQ(cache.at(render::detail::MakeOpaqueRayTracingSectionKey({3, 1}, opaque)), 1);
        EXPECT_NE(full, render::detail::MakeOpaqueRayTracingSectionKey({3, 2}, opaque));
    }

    TEST(RayTracingSectionSelectionTest, BlendedOnlyMeshDoesNotEnterOpaqueScene)
    {
        const std::array<std::optional<render::MaterialDrawClass>, 2> classes{
            render::MaterialDrawClass::AlphaBlend, std::nullopt};
        EXPECT_TRUE(render::detail::MakeOpaqueRayTracingSectionKey({3, 1}, classes)
                        .section_indices.empty());
    }

    TEST(PathTraceHistorySignatureTest, ChangesForEveryAccumulationInput)
    {
        using render::detail::ComputePathTraceHistorySignature;
        using render::detail::PathTraceHistorySignatureInput;

        PathTraceHistorySignatureInput input{};
        input.width = 1094;
        input.height = 619;
        input.scene_signature = 42;
        input.geometry_count = 8;
        input.pipeline_id = 3;
        input.pipeline_generation = 2;
        input.view_projection[0] = 1.0f;
        input.view_projection[5] = 1.0f;
        input.view_projection[10] = 1.0f;
        input.view_projection[15] = 1.0f;
        input.camera_position = {0.0f, 1.0f, 5.0f};
        const uint64_t baseline = ComputePathTraceHistorySignature(input);
        EXPECT_EQ(ComputePathTraceHistorySignature(input), baseline);

        auto changed = input;
        ++changed.width;
        EXPECT_NE(ComputePathTraceHistorySignature(changed), baseline);
        changed = input;
        ++changed.height;
        EXPECT_NE(ComputePathTraceHistorySignature(changed), baseline);
        changed = input;
        ++changed.scene_signature;
        EXPECT_NE(ComputePathTraceHistorySignature(changed), baseline);
        changed = input;
        ++changed.geometry_count;
        EXPECT_NE(ComputePathTraceHistorySignature(changed), baseline);
        changed = input;
        ++changed.material_signature;
        EXPECT_NE(ComputePathTraceHistorySignature(changed), baseline);
        changed = input;
        ++changed.pipeline_id;
        EXPECT_NE(ComputePathTraceHistorySignature(changed), baseline);
        changed = input;
        ++changed.pipeline_generation;
        EXPECT_NE(ComputePathTraceHistorySignature(changed), baseline);
        changed = input;
        ++changed.shader_signature;
        EXPECT_NE(ComputePathTraceHistorySignature(changed), baseline);
        changed = input;
        ++changed.probe_mode;
        EXPECT_NE(ComputePathTraceHistorySignature(changed), baseline);
        changed = input;
        changed.light_parameters[4] += 0.25f;
        EXPECT_NE(ComputePathTraceHistorySignature(changed), baseline);
        changed = input;
        changed.ray_parameters[2] += 0.001f;
        EXPECT_NE(ComputePathTraceHistorySignature(changed), baseline);
        changed = input;
        changed.batch_samples_per_dispatch = 4;
        EXPECT_EQ(ComputePathTraceHistorySignature(changed), baseline);
        changed = input;
        ++changed.integrator_parameters[0];
        EXPECT_NE(ComputePathTraceHistorySignature(changed), baseline);
        changed = input;
        ++changed.rng_seed;
        EXPECT_NE(ComputePathTraceHistorySignature(changed), baseline);
        changed = input;
        ++changed.rng_policy_version;
        EXPECT_NE(ComputePathTraceHistorySignature(changed), baseline);
        changed = input;
        changed.view_projection[12] += 0.25f;
        EXPECT_NE(ComputePathTraceHistorySignature(changed), baseline);
        changed = input;
        changed.camera_position[0] += 0.25f;
        EXPECT_NE(ComputePathTraceHistorySignature(changed), baseline);
    }

    TEST(PathTraceHistorySignatureTest, ReconstructionTransitionPreservesHistoryMode)
    {
        render::PathTraceSettings settings{};
        settings.reconstruction = render::PathTraceReconstruction::GuidedPreview;
        const auto moving_mode = render::PackPathTraceHistoryMode(settings);
        settings.reconstruction = render::PathTraceReconstruction::Raw;
        EXPECT_EQ(render::PackPathTraceHistoryMode(settings), moving_mode);
        settings.reconstruction = render::PathTraceReconstruction::VarianceDenoise;
        EXPECT_EQ(render::PackPathTraceHistoryMode(settings), moving_mode);
        settings.direct_light_sampling = render::PathTraceDirectLightSampling::UniformOneLight;
        EXPECT_NE(render::PackPathTraceHistoryMode(settings), moving_mode);
    }

    TEST(PathTraceHistorySignatureTest, ReportsMaterialResidencyAndCameraInvalidation)
    {
        using render::detail::DescribePathTraceHistoryChange;
        render::detail::PathTraceHistorySignatureInput previous{};
        auto current = previous;
        ++current.material_signature;
        EXPECT_STREQ(DescribePathTraceHistoryChange(previous, current), "materials_changed");
        current = previous;
        current.camera_position[0] = 0.5f;
        EXPECT_STREQ(DescribePathTraceHistoryChange(previous, current), "camera_changed");
        current = previous;
        ++current.probe_mode;
        EXPECT_STREQ(DescribePathTraceHistoryChange(previous, current), "integrator_changed");
    }

    TEST(PathTraceSettingsTest, SingleLightPreviewPreservesVisibilityAndBouncePolicy)
    {
        using render::ApplyLegacyPathTraceProbeMode;
        using render::PackPathTraceShaderMode;
        using render::PathTraceDirectLightSampling;
        using render::PathTraceProbeMode;
        using render::PathTraceReconstruction;
        using render::PathTraceSettings;
        using render::PathTraceVisibilityMethod;

        PathTraceSettings settings{};
        settings.visibility_method = PathTraceVisibilityMethod::RayQuery;
        settings.maximum_continuation_bounces = 8;
        const PathTraceSettings preview = ApplyLegacyPathTraceProbeMode(
            settings, PathTraceProbeMode::SingleLightPreview);

        EXPECT_TRUE(render::IsValidPathTraceSettings(preview));
        EXPECT_EQ(preview.visibility_method, PathTraceVisibilityMethod::RayQuery);
        EXPECT_EQ(preview.samples_per_dispatch, 1u);
        EXPECT_EQ(preview.maximum_continuation_bounces, 8u);
        EXPECT_EQ(preview.reconstruction, PathTraceReconstruction::GuidedPreview);
        EXPECT_EQ(preview.direct_light_sampling,
                  PathTraceDirectLightSampling::UniformOneLight);
        EXPECT_NE(PackPathTraceShaderMode(preview) & (1u << 11u), 0u);
    }

    TEST(PathTraceSettingsTest, ParsesIndependentEstimatorAndReconstructionSettings)
    {
        using render::ParsePathTraceDirectLightSampling;
        using render::ParsePathTraceOutputProbe;
        using render::ParsePathTraceReconstruction;
        using render::ParsePathTraceSamplingPolicy;
        using render::ParsePathTraceVisibilityMethod;
        using render::PathTraceDirectLightSampling;
        using render::PathTraceOutputProbe;
        using render::PathTraceReconstruction;
        using render::PathTraceVisibilityMethod;

        const auto visibility = ParsePathTraceVisibilityMethod("ray_query");
        const auto reconstruction = ParsePathTraceReconstruction("raw");
        const auto sampling = ParsePathTraceDirectLightSampling("all_lights");
        const auto policy = ParsePathTraceSamplingPolicy("adaptive_camera_motion");
        const auto output = ParsePathTraceOutputProbe("beauty");
        ASSERT_TRUE(visibility.has_value());
        ASSERT_TRUE(reconstruction.has_value());
        ASSERT_TRUE(sampling.has_value());
        ASSERT_TRUE(policy.has_value());
        ASSERT_TRUE(output.has_value());
        EXPECT_EQ(*visibility, PathTraceVisibilityMethod::RayQuery);
        EXPECT_EQ(*reconstruction, PathTraceReconstruction::Raw);
        EXPECT_EQ(*sampling, PathTraceDirectLightSampling::AllLights);
        EXPECT_EQ(*policy, render::PathTraceSamplingPolicy::AdaptiveCameraMotion);
        EXPECT_EQ(*output, PathTraceOutputProbe::Beauty);
        EXPECT_FALSE(ParsePathTraceReconstruction("guided").has_value());

        render::PathTraceSettings settings{};
        settings.visibility_method = *visibility;
        settings.samples_per_dispatch = 1;
        settings.maximum_continuation_bounces = 8;
        settings.reconstruction = *reconstruction;
        settings.direct_light_sampling = *sampling;
        settings.sampling_policy = *policy;
        settings.output_probe = *output;
        EXPECT_TRUE(render::IsValidPathTraceSettings(settings));
        EXPECT_EQ(render::PackPathTraceShaderMode(settings) & (1u << 10u), 0u);
        EXPECT_EQ(render::PackPathTraceShaderMode(settings) & (1u << 11u), 0u);
        EXPECT_TRUE(render::IsValidPathTraceSettings(settings));
    }

    TEST(PathTraceSettingsTest, AdaptiveSingleSppUsesFrameSequenceIndependentOfDenoiser)
    {
        using render::PackPathTraceShaderMode;
        using render::PathTraceSamplingPolicy;
        using render::PathTraceSettings;

        PathTraceSettings settings{};
        settings.samples_per_dispatch = 1;
        settings.reconstruction = render::PathTraceReconstruction::VarianceDenoise;
        EXPECT_NE(PackPathTraceShaderMode(settings) & (1u << 12u), 0u);

        settings.samples_per_dispatch = 2;
        EXPECT_NE(PackPathTraceShaderMode(settings) & (1u << 12u), 0u);

        settings.sampling_policy = PathTraceSamplingPolicy::Fixed;
        settings.samples_per_dispatch = 1;
        EXPECT_EQ(PackPathTraceShaderMode(settings) & (1u << 12u), 0u);
    }

    TEST(PathTraceAdaptiveSppTest, RequiresMotionThresholdAndStillFramesBeforeSettling)
    {
        using render::detail::EvaluatePathTraceAdaptiveSpp;
        using render::detail::PathTraceAdaptiveSppState;
        using render::detail::PathTraceCameraMotionSample;

        PathTraceAdaptiveSppState state{};
        PathTraceCameraMotionSample camera{};
        auto decision = EvaluatePathTraceAdaptiveSpp(state, camera, 0.02f, 0.2f, 3u);
        EXPECT_TRUE(decision.camera_moving);
        state = decision.next_state;

        decision = EvaluatePathTraceAdaptiveSpp(state, camera, 0.02f, 0.2f, 3u);
        EXPECT_TRUE(decision.camera_moving);
        state = decision.next_state;
        decision = EvaluatePathTraceAdaptiveSpp(state, camera, 0.02f, 0.2f, 3u);
        EXPECT_TRUE(decision.camera_moving);
        state = decision.next_state;
        decision = EvaluatePathTraceAdaptiveSpp(state, camera, 0.02f, 0.2f, 3u);
        EXPECT_FALSE(decision.camera_moving);
        state = decision.next_state;

        camera.position[0] = 0.03f;
        decision = EvaluatePathTraceAdaptiveSpp(state, camera, 0.02f, 0.2f, 3u);
        EXPECT_TRUE(decision.camera_moving);
        EXPECT_EQ(decision.stable_frames, 0u);
    }

    TEST(PathTraceAdaptiveSppTest, AccumulatesSubthresholdTravelAndWrapsYaw)
    {
        using render::detail::EvaluatePathTraceAdaptiveSpp;
        using render::detail::PathTraceAdaptiveSppState;
        using render::detail::PathTraceCameraMotionSample;

        PathTraceAdaptiveSppState state{};
        PathTraceCameraMotionSample camera{};
        camera.rotation_degrees[1] = 179.9f;
        for (uint32_t frame = 0; frame < 5u; ++frame)
        {
            state = EvaluatePathTraceAdaptiveSpp(
                state, camera, 0.02f, 0.3f, 4u).next_state;
        }
        EXPECT_FALSE(state.camera_moving);
        camera.rotation_degrees[1] = -179.9f;
        auto wrapped = EvaluatePathTraceAdaptiveSpp(state, camera, 0.02f, 0.3f, 4u);
        EXPECT_FALSE(wrapped.camera_moving);
        state = wrapped.next_state;

        camera.rotation_degrees[1] = -179.9f;
        camera.position[0] = 0.01f;
        auto decision = EvaluatePathTraceAdaptiveSpp(state, camera, 0.02f, 0.3f, 4u);
        EXPECT_FALSE(decision.camera_moving);
        state = decision.next_state;
        camera.position[0] = 0.02f;
        decision = EvaluatePathTraceAdaptiveSpp(state, camera, 0.02f, 0.3f, 4u);
        EXPECT_TRUE(decision.camera_moving);
    }

    TEST(PathTraceAdaptiveSppTest, StepsFromFourToTwoToOneSppWithoutResettingHistory)
    {
        using render::detail::PathTraceAdaptiveSppPhase;
        using render::detail::SelectPathTraceAdaptiveSpp;

        const render::PathTraceSettings defaults{};
        EXPECT_EQ(defaults.adaptive_moving_reconstruction,
                  render::PathTraceReconstruction::GuidedPreview);
        EXPECT_EQ(defaults.sampling_policy,
                  render::PathTraceSamplingPolicy::AdaptiveCameraMotion);
        EXPECT_TRUE(render::IsValidPathTraceSettings(defaults));
        EXPECT_EQ(defaults.quality_2spp_sample_threshold, 100u);
        EXPECT_EQ(defaults.quality_1spp_sample_threshold, 200u);
        EXPECT_EQ(defaults.settled_samples_per_dispatch, 4u);
        EXPECT_EQ(defaults.quality_2spp_samples_per_dispatch, 2u);
        EXPECT_EQ(defaults.quality_maintenance_samples_per_dispatch, 1u);

        auto selected = SelectPathTraceAdaptiveSpp(
            true, 800u, 100u, 200u, 1u, 4u, 2u, 1u);
        EXPECT_EQ(selected.phase, PathTraceAdaptiveSppPhase::Moving);
        EXPECT_EQ(selected.samples_per_dispatch, 1u);

        selected = SelectPathTraceAdaptiveSpp(
            false, 96u, 100u, 200u, 1u, 4u, 2u, 1u);
        EXPECT_EQ(selected.phase, PathTraceAdaptiveSppPhase::ConvergingHighSpp);
        EXPECT_EQ(selected.samples_per_dispatch, 4u);
        const auto at_threshold = render::detail::CommitPathTraceHistoryProgress(
            {96u, 0u}, true, false, false, true, selected.samples_per_dispatch);
        ASSERT_EQ(at_threshold.sample_count, 100u);

        selected = SelectPathTraceAdaptiveSpp(
            false, at_threshold.sample_count, 100u, 200u, 1u, 4u, 2u, 1u);
        EXPECT_EQ(selected.phase, PathTraceAdaptiveSppPhase::ConvergingMediumSpp);
        EXPECT_EQ(selected.samples_per_dispatch, 2u);
        const auto near_quality = render::detail::CommitPathTraceHistoryProgress(
            {198u, at_threshold.write_index}, true, false, false, true,
            selected.samples_per_dispatch);
        ASSERT_EQ(near_quality.sample_count, 200u);

        selected = SelectPathTraceAdaptiveSpp(
            false, near_quality.sample_count, 100u, 200u, 1u, 4u, 2u, 1u);
        EXPECT_EQ(selected.phase, PathTraceAdaptiveSppPhase::QualityMaintenance);
        EXPECT_EQ(selected.samples_per_dispatch, 1u);
        const auto maintained = render::detail::CommitPathTraceHistoryProgress(
            near_quality, true, false, false, true, selected.samples_per_dispatch);
        EXPECT_EQ(maintained.sample_count, 201u);
    }

    TEST(PathTraceAdaptiveSppTest, UsesConfiguredDenoiseWhileMovingAndRawWhenStable)
    {
        using render::PathTraceReconstruction;
        using render::detail::SelectAdaptivePathTraceReconstruction;

        EXPECT_EQ(SelectAdaptivePathTraceReconstruction(
                      true, PathTraceReconstruction::VarianceDenoise),
                  PathTraceReconstruction::VarianceDenoise);
        EXPECT_EQ(SelectAdaptivePathTraceReconstruction(
                      false, PathTraceReconstruction::VarianceDenoise),
                  PathTraceReconstruction::Raw);
        EXPECT_EQ(SelectAdaptivePathTraceReconstruction(
                      true, PathTraceReconstruction::GuidedPreview),
                  PathTraceReconstruction::GuidedPreview);
    }

    TEST(PathTraceHistoryProgressTest, FailedFrameDoesNotAdvanceOrSwapHistory)
    {
        using render::detail::CommitPathTraceHistoryProgress;
        using render::detail::PathTraceHistoryProgress;

        const PathTraceHistoryProgress current{128, 1};
        EXPECT_EQ(CommitPathTraceHistoryProgress(current, true, false, true, true, 4),
                  current);
        EXPECT_EQ(CommitPathTraceHistoryProgress(current, true, true, false, true, 4),
                  current);
        EXPECT_EQ(CommitPathTraceHistoryProgress(current, false, false, false, true, 4),
                  current);
        EXPECT_EQ(CommitPathTraceHistoryProgress(current, true, false, false, false, 4),
                  current);

        EXPECT_EQ(CommitPathTraceHistoryProgress(current, true, false, false, true, 4),
                  (PathTraceHistoryProgress{132, 0}));
    }

    TEST(PathTraceHistoryProgressTest, RandomFrameIndexAdvancesOnlyOnCommittedPathTraceFrames)
    {
        using render::detail::CommitPathTraceRandomFrameIndex;

        constexpr uint32_t current = 17;
        EXPECT_EQ(CommitPathTraceRandomFrameIndex(current, false, false, false, true, 1), current);
        EXPECT_EQ(CommitPathTraceRandomFrameIndex(current, true, true, false, true, 1), current);
        EXPECT_EQ(CommitPathTraceRandomFrameIndex(current, true, false, true, true, 1), current);
        EXPECT_EQ(CommitPathTraceRandomFrameIndex(current, true, false, false, false, 1), current);
        EXPECT_EQ(CommitPathTraceRandomFrameIndex(current, true, false, false, true, 1), current + 1);
        EXPECT_EQ(CommitPathTraceRandomFrameIndex(current, true, false, false, true, 4), current + 4);
    }

    TEST(RenderSubmissionExecutorTest, PreparesAndRecordsGenericWorkInOrder)
    {
        const auto probe = std::make_shared<BackendProbe>();
        FakeBackend backend(probe);
        backend.Initialize({});

        render::FrameContext frame;
        frame.Initialize(backend, 256u);
        frame.Begin(0u, {1u, 0.0f, 1.0f / 60.0f}, {64u, 64u});

        graphics::BufferDesc buffer_desc{};
        buffer_desc.role = graphics::BufferRole::Vertex;
        buffer_desc.update_mode = graphics::BufferUpdateMode::PerFrame;
        buffer_desc.capacity_bytes = 64u;
        const graphics::BufferHandle position_buffer =
            backend.CreateBuffer(buffer_desc, {});
        const graphics::RenderTargetDesc target_desc{
            64u, 64u, 1u, {graphics::RenderTargetColorAttachment{}}, std::nullopt};
        const graphics::RenderTargetHandle target = backend.CreateRenderTarget(target_desc);

        render::RenderSubmission submission{};
        submission.buffer_writes.push_back({position_buffer, 0u, {std::byte{7}}});
        render::SubmissionPass pass{};
        pass.target = target;
        render::SubmissionDraw draw{};
        draw.pipeline = {20u, 0u};
        draw.geometry.vertices = {{0u, position_buffer, 0u}};
        draw.geometry.indices = {{21u, 0u}, 0u, graphics::IndexElementType::UInt16};
        draw.viewport = {0.0f, 0.0f, 64.0f, 64.0f, 0.0f, 1.0f};
        draw.index_count = 3u;
        draw.uniforms.push_back({0u, 0u, {std::byte{1}, std::byte{2}}});
        draw.textures.push_back({0u, 1u, {22u, 0u}, {23u, 0u}});
        pass.draws.push_back(std::move(draw));
        submission.passes.push_back(std::move(pass));

        const render::RenderSubmissionExecutionResult result =
            render::RenderSubmissionExecutor::Execute(
                submission, frame, *backend.GetCommandRecorder());
        ASSERT_TRUE(result.succeeded) << result.diagnostic;
        EXPECT_EQ(result.pass_count, 1u);
        EXPECT_EQ(result.draw_count, 1u);
        EXPECT_EQ(result.upload_bytes, 1u);
        EXPECT_EQ(result.uniform_bytes, 2u);
        EXPECT_EQ(result.binding_count, 1u);
        EXPECT_EQ(probe->events.back(), "end_target");

        frame.End();
        frame.Cleanup();
        backend.DestroyRenderTarget(target);
        backend.Cleanup();
    }

    render::PreparedRenderAssetCatalogBuild BuildPreparedAssetRecords(
        const std::vector<asset::AssetID> &extra_textures, bool instanced, bool diagnostic_program_enabled)
    {
        render::PreparedRenderAssetCatalogBuild build;
        build.graphics_api = GraphicsAPIType::GRAPHICS_API_OPENGL;
        const asset::AssetID vertex_id{1, 1, asset::AssetType::KPAT_Shader};
        const asset::AssetID fragment_id{2, 1, asset::AssetType::KPAT_Shader};
        const asset::AssetID program_id{3, 1, asset::AssetType::KPAT_ShaderProgram};

        auto make_shader = [](ShaderStage stage)
        {
            auto shader = std::make_shared<asset::ShaderResource>();
            shader->status = asset::ShaderStatus::Ready;
            shader->data = std::make_shared<data::ShaderData>();
            shader->data->stage = stage;
            shader->data->api = GraphicsAPIType::GRAPHICS_API_OPENGL;
            shader->data->source = "void main() {}";
            shader->desc.stage = stage;
            shader->format = ShaderFormat::SHADER_FORMAT_GLSL;
            return shader;
        };
        build.records.push_back({vertex_id, make_shader(ShaderStage::SHADER_STAGE_VERTEX), {}});
        build.records.push_back({fragment_id, make_shader(ShaderStage::SHADER_STAGE_FRAGMENT), {}});
        auto program = std::make_shared<asset::ShaderProgramResource>();
        program->BindData(ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL,
                          vertex_id);
        program->BindData(ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL,
                          fragment_id);
        if (instanced)
        {
            program->BindData(ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL,
                              vertex_id, asset::ShaderProgramVariant::Instanced);
            program->BindData(ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL,
                              fragment_id, asset::ShaderProgramVariant::Instanced);
        }
        build.records.push_back({program_id, program, {vertex_id, fragment_id}});

        auto make_texture = [](uint32_t value)
        {
            auto texture = std::make_shared<asset::TextureResource>();
            texture->data->width = 1;
            texture->data->height = 1;
            texture->data->pixels.resize(4, static_cast<uint8_t>(value));
            return texture;
        };
        const asset::AssetID white_id{4, 1, asset::AssetType::KPAT_Texture};
        const asset::AssetID normal_id{5, 1, asset::AssetType::KPAT_Texture};
        build.records.push_back({white_id, make_texture(255), {}});
        build.records.push_back({normal_id, make_texture(128), {}});
        for (const asset::AssetID extra : extra_textures)
        {
            const auto texture = asset::AssetManager::GetInstance().GetResource<asset::TextureResource>(extra);
            if (texture)
            {
                build.records.push_back({extra, texture, {}});
                if (texture->data && texture->data->format == TextureFormat::TEXTURE_FORMAT_RGBA16F &&
                    texture->data->pixels.size() >= 64)
                {
                    resource::EnvironmentIblData ibl{};
                    ibl.irradiance.width = 1;
                    ibl.irradiance.height = 1;
                    ibl.irradiance.format = TextureFormat::TEXTURE_FORMAT_RGBA16F;
                    ibl.irradiance.pixels.resize(8, 0);
                    ibl.prefiltered_radiance.width = 1;
                    ibl.prefiltered_radiance.height = 1;
                    ibl.prefiltered_radiance.format = TextureFormat::TEXTURE_FORMAT_RGBA16F;
                    ibl.prefiltered_radiance.pixels.resize(8, 0);
                    ibl.brdf_lut.width = 1;
                    ibl.brdf_lut.height = 1;
                    ibl.brdf_lut.format = TextureFormat::TEXTURE_FORMAT_RGBA16F;
                    ibl.brdf_lut.pixels.resize(8, 0);
                    ibl.prefilter_level_count = 1;
                    build.environment_ibl.push_back({extra, std::move(ibl)});
                }
            }
        }
        for (const auto &requirement : render::GetBuiltInRenderAssetRequirements())
        {
            build.built_ins[static_cast<size_t>(requirement.role)] =
                requirement.expected_type == asset::AssetType::KPAT_Texture
                    ? (requirement.role == render::BuiltInRenderAsset::DefaultWhiteTexture
                           ? white_id
                           : normal_id)
                    : program_id;
        }
        if (diagnostic_program_enabled)
        {
            const asset::AssetID diagnostic_id{90001, 1, asset::AssetType::KPAT_ShaderProgram};
            auto diagnostic_program = std::make_shared<asset::ShaderProgramResource>();
            for (const auto variant : {asset::ShaderProgramVariant::Bound,
                                       asset::ShaderProgramVariant::Instanced})
            {
                diagnostic_program->BindData(ShaderStage::SHADER_STAGE_VERTEX,
                    ShaderFormat::SHADER_FORMAT_GLSL, vertex_id, variant);
                diagnostic_program->BindData(ShaderStage::SHADER_STAGE_FRAGMENT,
                    ShaderFormat::SHADER_FORMAT_GLSL, fragment_id, variant);
            }
            build.records.push_back({diagnostic_id, diagnostic_program, {vertex_id, fragment_id}});
            build.built_ins[static_cast<size_t>(render::BuiltInRenderAsset::GeometryTrianglesProgram)] = diagnostic_id;
        }
        return build;
    }

    std::shared_ptr<const render::PreparedRenderAssetCatalog> BuildPreparedCatalog(
        const std::vector<asset::AssetID> &extra_textures = {},
        std::shared_ptr<const data::PipelineArtifact> pipeline = {}, bool instanced = false,
        bool diagnostic_program_enabled = false)
    {
        auto build = BuildPreparedAssetRecords(extra_textures, instanced, diagnostic_program_enabled);
        test::AddProductionPipeline(build, std::move(pipeline));
        std::string diagnostic;
        auto catalog = render::PreparedRenderAssetCatalog::Create(std::move(build), diagnostic);
        return catalog ? std::make_shared<const render::PreparedRenderAssetCatalog>(std::move(*catalog))
                       : nullptr;
    }

    TEST(RenderResourceResolverTest, GBufferPipelineMatchesTemporalAttachmentAndUniformStages)
    {
        auto probe = std::make_shared<BackendProbe>();
        FakeBackend backend(probe);
        const auto prepared_assets = BuildPreparedCatalog();
        ASSERT_NE(prepared_assets, nullptr);
        const asset::AssetID program_id = prepared_assets->GetBuiltIn(
            render::BuiltInRenderAsset::GBufferDebugProgram);
        const auto program = prepared_assets->Get<asset::ShaderProgramResource>(program_id);
        ASSERT_NE(program, nullptr);

        render::RenderResourceResolver resolver(backend, *prepared_assets);
        const auto pipeline = resolver.GetOrCreateDefaultPipeline(
            program_id, *program, nullptr, false, render::MaterialPass::GBuffer);
        ASSERT_TRUE(pipeline.IsValid());
        ASSERT_EQ(probe->pipelines.size(), 1u);

        const auto &description = probe->pipelines.front();
        ASSERT_EQ(description.color_attachment_formats.size(), 7u);
        EXPECT_EQ(description.color_attachment_formats[6], TextureFormat::TEXTURE_FORMAT_RGBA16F);
        EXPECT_EQ(description.color_attachment_formats[4],
                  TextureFormat::TEXTURE_FORMAT_RGBA16F);
        EXPECT_EQ(description.color_attachment_formats[5],
                  TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM);
        ASSERT_EQ(description.descriptor_binding_descs.size(), 1u);
        const auto &bindings = description.descriptor_binding_descs.front();
        const auto uses_stages = [&bindings](uint32_t binding,
                                             ShaderStage expected_stage)
        {
            const auto descriptor = std::find_if(
                bindings.begin(), bindings.end(),
                [binding](const graphics::DescriptorBindingDesc &candidate)
                { return candidate.binding == binding; });
            return descriptor != bindings.end() &&
                   descriptor->stage_flag == expected_stage;
        };
        EXPECT_TRUE(uses_stages(0, ShaderStage::SHADER_STAGE_VERTEX_FRAGMENT));
        EXPECT_TRUE(uses_stages(1, ShaderStage::SHADER_STAGE_VERTEX_FRAGMENT));
        resolver.Cleanup();
    }

    TEST(CaptureViewPassTest, DeclaresMotionVectorTextureBinding)
    {
        auto probe = std::make_shared<BackendProbe>();
        FakeBackend backend(probe);
        const auto prepared_assets = BuildPreparedCatalog();
        ASSERT_NE(prepared_assets, nullptr);

        render::CaptureViewPass pass;
        ASSERT_TRUE(pass.PrepareResources(backend, *prepared_assets));
        ASSERT_EQ(probe->pipelines.size(), 1u);
        ASSERT_EQ(probe->pipelines.front().descriptor_binding_descs.size(), 1u);
        const auto &bindings = probe->pipelines.front().descriptor_binding_descs.front();
        const auto motion = std::find_if(
            bindings.begin(), bindings.end(),
            [](const graphics::DescriptorBindingDesc &binding)
            { return binding.binding == 13; });
        ASSERT_NE(motion, bindings.end());
        EXPECT_EQ(motion->descriptor_type,
                  graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER);
        EXPECT_EQ(motion->stage_flag, ShaderStage::SHADER_STAGE_FRAGMENT);
        pass.Cleanup(backend);
    }

    struct InitFixtures
    {
        EventDispatcher<ResizeEvent> resize_dispatcher;
        int native_window_token = 0;
        std::vector<asset::AssetID> extra_textures;

        render::RenderSystemInitInfo Info(const render::RenderBackendFactory &factory)
        {
            render::RenderSystemInitInfo info{};
            info.api_type = GraphicsAPIType::GRAPHICS_API_OPENGL;
            info.native_window = &native_window_token;
            info.resize_dispatcher = &resize_dispatcher;
            info.prepared_assets = BuildPreparedCatalog(extra_textures);
            info.backend_factory = factory;
            return info;
        }
    };

    asset::AssetID RegisterEnvironmentTexture(const char *path, TextureFormat format,
                                              bool malformed = false)
    {
        auto texture_resource = std::make_shared<asset::TextureResource>();
        texture_resource->data->width = 4;
        texture_resource->data->height = 2;
        texture_resource->data->format = format;
        texture_resource->data->pixels.resize(
            malformed ? 1u : 4u * 2u * 4u * sizeof(uint16_t), 0);

        asset::AssetRegisterInfo texture_info{};
        texture_info.resource = texture_resource;
        texture_info.path = path;
        texture_info.name = path;
        texture_info.type = asset::AssetType::KPAT_Texture;
        return asset::AssetManager::GetInstance().RegisterAsset(texture_info);
    }

    render::RenderProfileSnapshot RecordDirectionalShadowCacheFrame(
        render::DeferredRenderer &renderer, graphics::RenderBackend &backend,
        render::FrameContext &frame_context, const render::RenderWorld &render_world,
        uint64_t frame_number, const Vector3f &camera_position,
        const Vector3f &light_direction)
    {
        render::RenderSceneFrameInput input{render_world};
        input.camera.SetPosition(camera_position);
        render::Light light{};
        light.handle = {42, 1};
        light.desc.type = render::LightType::Directional;
        light.desc.shadow = render::ShadowHandle{7, 1};
        light.desc.type_data = render::DirectionalLightData{light_direction};
        input.lights.push_back(light);
        input.is_shadow_handle_valid = [](render::ShadowHandle) { return true; };

        EXPECT_TRUE(renderer.PrepareFrame(input));
        backend.BeginFrame();
        frame_context.Begin(backend.GetCurrentFrameIndex(),
                            {frame_number, 0.0f, 1.0f / 60.0f},
                            backend.GetRenderExtent());
        renderer.RecordFrame(frame_context, input);
        EXPECT_TRUE(renderer.ExecuteEditorCompositePass([] {}));
        EXPECT_TRUE(renderer.FinalizeFrame());
        frame_context.End();
        backend.EndFrame();
        renderer.CommitSubmittedFrame(true);
        return renderer.GetProfileSnapshot();
    }
}

TEST(SceneDrawRecorderTest, ReusesSectionPacketsUntilWorldRevisionChanges)
{
    auto probe = std::make_shared<BackendProbe>();
    FakeBackend backend(probe);
    const auto prepared_assets = BuildPreparedCatalog();
    ASSERT_NE(prepared_assets, nullptr);
    render::RenderResourceResolver resolver(backend, *prepared_assets);
    render::SceneDrawRecorder recorder;

    render::MeshProxy visible{};
    visible.handle = {4u, 1u};
    visible.flags.visible = true;
    recorder.BeginFrame({visible}, 10u);
    const auto &first = recorder.BuildSectionCandidates(resolver);
    ASSERT_EQ(first.size(), 1u);
    const auto &cached = recorder.BuildSectionCandidates(resolver);
    EXPECT_EQ(&first, &cached);
    EXPECT_EQ(recorder.GetProfileCounters().section_packet_build_calls, 1u);

    render::MeshProxy hidden = visible;
    hidden.flags.visible = false;
    recorder.BeginFrame({hidden}, 11u);
    EXPECT_TRUE(recorder.BuildSectionCandidates(resolver).empty());
    EXPECT_EQ(recorder.GetProfileCounters().section_packet_build_calls, 1u);

    resolver.Cleanup();
}

TEST(FrameContextTest, StableUniformRetainsOwnedBytesAcrossFramesAndRangeChanges)
{
    FakeBackend backend(std::make_shared<BackendProbe>());
    render::FrameContext frame;
    frame.Initialize(backend, 4096);
    frame.Begin(0, {1, 0, 1.0f / 60.0f}, {320, 200});
    std::array<uint32_t, 4> source{1, 2, 3, 4};
    const auto original = source;
    const auto first = frame.UpdateStableUniform(7, source);
    ASSERT_TRUE(first.IsValid());
    source[0] = 99;
    const auto same = frame.UpdateStableUniform(7, original);
    EXPECT_EQ(same.offset, first.offset);
    EXPECT_EQ(frame.GetProfileCounters().uniform_writes, 1);
    frame.End();
    frame.Begin(0, {2, 0, 1.0f / 60.0f}, {320, 200});
    EXPECT_EQ(frame.UpdateStableUniform(7, original).offset, first.offset);
    EXPECT_EQ(frame.GetProfileCounters().uniform_writes, 0);
    const auto changed = frame.UpdateStableUniform(7, source);
    ASSERT_TRUE(changed.IsValid());
    EXPECT_EQ(frame.GetProfileCounters().uniform_writes, 1);
    EXPECT_EQ(std::memcmp(changed.mapped, source.data(), sizeof(source)), 0);
    ASSERT_TRUE(frame.WriteFrameBuffer(changed.buffer, changed.offset, std::as_bytes(std::span{source})));
    ASSERT_TRUE(frame.UpdateStableUniform(7, source).IsValid());
    EXPECT_EQ(frame.GetProfileCounters().uniform_writes, 2);
    const std::array<uint32_t, 8> larger{8, 7, 6, 5, 4, 3, 2, 1};
    const auto resized = frame.UpdateStableUniform(7, larger);
    ASSERT_TRUE(resized.IsValid());
    EXPECT_EQ(resized.range, sizeof(larger));
    EXPECT_EQ(std::memcmp(resized.mapped, larger.data(), sizeof(larger)), 0);
    EXPECT_EQ(frame.GetProfileCounters().uniform_writes, 3);
    frame.Cleanup();
}

TEST(FrameContextTest, ReusesStableBindingSetAndPublishesDynamicOffsets)
{
    auto probe = std::make_shared<BackendProbe>();
    FakeBackend backend(probe);
    render::FrameContext frame;
    frame.Initialize(backend, 1024);
    frame.Begin(0, {1, 0.0f, 1.0f / 60.0f}, {320, 200});

    const graphics::PipelineHandle pipeline{1, 0};
    const render::UniformAllocation per_pass =
        frame.UpdateStableUniform(1, uint32_t{11});
    const render::UniformAllocation per_object =
        frame.UpdateStableUniform(2, uint32_t{22});
    ASSERT_TRUE(per_pass.IsValid());
    ASSERT_TRUE(per_object.IsValid());
    const std::vector<graphics::ResourceBinding> bindings{
        graphics::UniformBufferBinding{0, 0, per_pass.buffer, per_pass.offset, per_pass.range},
        graphics::UniformBufferBinding{0, 1, per_object.buffer, per_object.offset, per_object.range}};

    const render::FrameResourceBinding first =
        frame.CreateOrGetStableBindingSet(3, pipeline, bindings);
    const render::FrameResourceBinding second =
        frame.CreateOrGetStableBindingSet(3, pipeline, bindings);
    ASSERT_TRUE(first.IsValid());
    ASSERT_TRUE(second.IsValid());
    EXPECT_EQ(first.descriptor_set, second.descriptor_set);
    EXPECT_EQ(first.dynamic_offsets, second.dynamic_offsets);
    EXPECT_EQ(first.dynamic_offsets.size(), 2u);
    EXPECT_EQ(probe->descriptor_set_create_count, 1);

    frame.Cleanup();
}

TEST(RenderSystemLifecycleTest, RejectsInvalidStateAndMakesShutdownIdempotent)
{
    render::RenderSystem system;
    EXPECT_EQ(system.GetLifecycleState(), render::RenderSystemLifecycleState::Uninitialized);
    EXPECT_FALSE(system.BeginFrame(1.0f / 60.0f));
    EXPECT_FALSE(system.EndFrame());
    EXPECT_FALSE(system.ExecuteEditorCompositePass([] {}));

    system.Shutdown();
    EXPECT_EQ(system.GetLifecycleState(), render::RenderSystemLifecycleState::ShutDown);
    system.Shutdown();
    EXPECT_EQ(system.GetLifecycleState(), render::RenderSystemLifecycleState::ShutDown);
}

TEST(RenderSystemLifecycleTest, PublishesCachedProcessGpuStatsAndClearsUnavailableValues)
{
    auto probe = std::make_shared<BackendProbe>();
    probe->gpu_stats = {25.5F, uint64_t{512} * 1024 * 1024, uint64_t{8} * 1024 * 1024 * 1024, 9};
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.InitializePresentation(fixtures.Info(
        [probe](GraphicsAPIType) { return std::make_unique<FakeBackend>(probe); })));
    ASSERT_TRUE(system.BeginFrame(1.0F / 60.0F)); ASSERT_TRUE(system.EndFrame());
    system.RecordPresentationTime(0.0);
    const auto metrics = system.GetPublishedMetrics();
    EXPECT_EQ(metrics.gpu_usage_percent, 25.5F);
    EXPECT_EQ(metrics.gpu_stats.local_usage_bytes, uint64_t{512} * 1024 * 1024);
    EXPECT_EQ(metrics.gpu_stats.sample_sequence, 9);
    probe->gpu_stats = {};
    ASSERT_TRUE(system.BeginFrame(1.0F / 60.0F)); ASSERT_TRUE(system.EndFrame());
    system.RecordPresentationTime(0.0);
    EXPECT_FALSE(system.GetPublishedMetrics().gpu_usage_percent.has_value());
    EXPECT_FALSE(system.GetPublishedMetrics().gpu_stats.local_usage_bytes.has_value());
}

TEST(RenderSystemLifecycleTest, SeparatesPresentationInitializationFromScenePromotion)
{
    auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    const render::RenderSystemInitInfo info = fixtures.Info(
        [probe](GraphicsAPIType) { return std::make_unique<FakeBackend>(probe); });

    ASSERT_TRUE(system.InitializePresentation(info));
    EXPECT_EQ(system.GetLifecycleState(), render::RenderSystemLifecycleState::PresentationReady);
    EXPECT_FALSE(system.GetSceneRenderTargetView().IsValid());
    EXPECT_EQ(system.GetMetrics().prepared_shader_count, 0U);
    EXPECT_EQ(system.GetMetrics().triangle_count, 0U);
    EXPECT_FALSE(system.GetMetrics().gpu_usage_percent.has_value());
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(system.EndFrame());
    EXPECT_EQ(system.GetLifecycleState(), render::RenderSystemLifecycleState::PresentationReady);
    EXPECT_FALSE(system.HasSceneRenderer());

    std::optional<render::TemporalAaSettingsApplyResult> apply_result;
    auto taa = system.GetRequestedTemporalAaSettings();
    taa.history_weight = 0.8f;
    ASSERT_TRUE(system.RequestTemporalAaSettings(taa, [&apply_result](auto result)
    {
        apply_result = result;
    }));
    EXPECT_FALSE(apply_result.has_value());

    ASSERT_TRUE(system.PromoteToScene(info.prepared_assets));
    EXPECT_EQ(system.GetLifecycleState(), render::RenderSystemLifecycleState::Ready);
    EXPECT_TRUE(system.HasSceneRenderer());
    EXPECT_TRUE(system.GetSceneRenderTargetView().IsValid());
    EXPECT_FALSE(apply_result.has_value());
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(apply_result.has_value());
    EXPECT_EQ(apply_result->outcome, render::RenderSettingsApplyOutcome::Applied);
    EXPECT_FLOAT_EQ(apply_result->active_settings.history_weight, 0.8f);
    ASSERT_TRUE(system.EndFrame());
    system.Shutdown();
    EXPECT_FALSE(system.HasSceneRenderer());
}

TEST(RenderSystemLifecycleTest, ReportsFailedCatalogPromotionAndAllowsRetry)
{
    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    const render::RenderSystemInitInfo info = fixtures.Info(
        [probe](GraphicsAPIType) { return std::make_unique<FakeBackend>(probe); });
    ASSERT_TRUE(system.Initialize(info));

    probe->fail_render_target_after = static_cast<int>(probe->targets.size());
    const uint64_t failed_serial =
        system.QueuePreparedAssetsUpdate(info.prepared_assets);
    ASSERT_NE(failed_serial, 0u);
    EXPECT_FALSE(system.BeginFrame(1.0f / 60.0f));
    const auto failed = system.GetPreparedAssetsUpdateResult(failed_serial);
    EXPECT_EQ(failed.status, render::PreparedAssetsUpdateStatus::Failed);
    EXPECT_FALSE(failed.diagnostic.empty());

    probe->fail_render_target_after = -1;
    const uint64_t retry_serial =
        system.QueuePreparedAssetsUpdate(info.prepared_assets);
    ASSERT_NE(retry_serial, 0u);
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    EXPECT_EQ(system.GetPreparedAssetsUpdateResult(retry_serial).status,
              render::PreparedAssetsUpdateStatus::Applied);
    EXPECT_TRUE(system.EndFrame());
    system.Shutdown();
}

TEST(RenderSystemLifecycleTest, SelectsViewportDebugTargetAtFrameBoundary)
{
    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(
        fixtures.Info([probe](GraphicsAPIType)
                      { return std::make_unique<FakeBackend>(probe); })));

    const graphics::RenderTargetView scene_view = system.GetDebugRenderTargetView();
    ASSERT_TRUE(scene_view.IsValid());
    EXPECT_EQ(system.GetDebugView(), render::CaptureView::SceneColor);

    system.SetDebugView(render::CaptureView::WorldNormal);
    // The request is intentionally deferred until BeginFrame, so the view
    // borrowed by the current editor composite remains frame-consistent.
    EXPECT_EQ(system.GetDebugView(), render::CaptureView::SceneColor);
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    const graphics::RenderTargetView debug_view = system.GetDebugRenderTargetView();
    ASSERT_TRUE(debug_view.IsValid());
    EXPECT_EQ(system.GetDebugView(), render::CaptureView::WorldNormal);
    EXPECT_EQ(system.GetSceneRenderTargetView().native_image_view, scene_view.native_image_view);
    EXPECT_NE(debug_view.native_image_view, scene_view.native_image_view);
    ASSERT_TRUE(system.EndFrame());

    system.SetDebugView(render::CaptureView::EngineWindow);
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    EXPECT_EQ(system.GetDebugView(), render::CaptureView::WorldNormal);
    ASSERT_TRUE(system.EndFrame());
    system.Shutdown();
}

TEST(RenderSystemLifecycleTest, DebugViewConsumersCanReleaseWithoutCancellingEachOther)
{
    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(
        fixtures.Info([probe](GraphicsAPIType)
                      { return std::make_unique<FakeBackend>(probe); })));

    system.SetDebugView(render::CaptureView::WorldNormal);
    system.SetDebugViewDemand(render::DebugViewConsumer::EditorDebugViewer,
                              render::CaptureView::BaseColor);
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    EXPECT_EQ(system.GetDebugView(), render::CaptureView::BaseColor);
    ASSERT_TRUE(system.EndFrame());

    system.SetDebugViewDemand(render::DebugViewConsumer::EditorDebugViewer, std::nullopt);
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    EXPECT_EQ(system.GetDebugView(), render::CaptureView::WorldNormal);
    ASSERT_TRUE(system.EndFrame());
    system.Shutdown();
}

TEST(RenderSystemLifecycleTest, PresentsDeclaredTransientExportOnlyDuringItsLease)
{
    auto source = test::LoadLegacyProductionPipeline()->document->canonical_source;
    const std::string before = "$imports.color", after = "$resources.presentation";
    for (size_t position = 0; (position = source.find(before, position)) != std::string::npos; position += after.size())
        source.replace(position, before.size(), after);
    const std::string resources = "\"resources\":{";
    const auto position = source.find(resources); ASSERT_NE(position, std::string::npos);
    source.insert(position + resources.size(), "\"presentation\":{\"kind\":\"texture\",\"format\":\"rgba8_srgb\",\"extent\":\"frame\"},");
    const auto parsed = data::ParsePipelineDocument(source, "transient-presentation.renderpipeline");
    ASSERT_TRUE(parsed);
    const auto artifact = resource::PreparePipelineArtifact(parsed.document); ASSERT_TRUE(artifact);
    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    auto info = fixtures.Info([probe](GraphicsAPIType) { return std::make_unique<FakeBackend>(probe); });
    info.prepared_assets = BuildPreparedCatalog({}, artifact.artifact);
    render::RenderSystem system; ASSERT_TRUE(system.Initialize(info));
    EXPECT_FALSE(system.GetSceneRenderTargetView().IsValid());
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    EXPECT_TRUE(system.GetSceneRenderTargetView().IsValid());
    EXPECT_EQ(system.GetSceneRenderTargetView().native_image_view, system.GetDebugRenderTargetView().native_image_view);
    ASSERT_TRUE(system.ExecuteEditorCompositePass([] {}));
    ASSERT_TRUE(system.EndFrame());
    EXPECT_FALSE(system.GetSceneRenderTargetView().IsValid());
    system.Shutdown();
}

TEST(RenderSystemLifecycleTest, AppliesCopiedPathTraceSettingsAtFrameBoundary)
{
    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(
        fixtures.Info([probe](GraphicsAPIType)
                      { return std::make_unique<FakeBackend>(probe); })));

    render::PathTraceSettings settings;
    settings.path_tracing_enabled = false;
    settings.samples_per_dispatch = 2;
    settings.maximum_continuation_bounces = 5;
    settings.reconstruction = render::PathTraceReconstruction::GuidedPreview;
    std::optional<render::PathTraceSettingsApplyResult> completion;
    EXPECT_TRUE(system.RequestPathTraceSettings(
        settings, [&completion](render::PathTraceSettingsApplyResult result)
        {
            completion = std::move(result);
        }));
    EXPECT_FALSE(completion.has_value());

    settings.samples_per_dispatch = 0;
    EXPECT_FALSE(system.RequestPathTraceSettings(settings));
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(completion.has_value());
    EXPECT_EQ(completion->outcome, render::PathTraceSettingsApplyOutcome::Applied);
    EXPECT_EQ(completion->active_settings.samples_per_dispatch, 2U);
    const render::RenderProfileSnapshot profile = system.GetMetrics().profile;
    EXPECT_FALSE(profile.path_trace_settings_requested.path_tracing_enabled);
    EXPECT_EQ(profile.path_trace_settings_requested.samples_per_dispatch, 2U);
    EXPECT_EQ(profile.path_trace_settings_requested.maximum_continuation_bounces, 5U);
    EXPECT_EQ(profile.path_trace_settings_requested.reconstruction,
              render::PathTraceReconstruction::GuidedPreview);
    ASSERT_TRUE(system.EndFrame());
    system.Shutdown();
}

TEST(RenderSystemLifecycleTest, CompletesTypedSettingsAtSafeFrameAndOnSupersession)
{
    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(
        fixtures.Info([probe](GraphicsAPIType)
                      { return std::make_unique<FakeBackend>(probe); })));
    ASSERT_TRUE(system.HasSceneRenderer());

    std::optional<render::PathTraceSettingsApplyResult> path_first;
    std::optional<render::PathTraceSettingsApplyResult> path_last;
    auto path = system.GetRequestedPathTraceSettings();
    path.samples_per_dispatch = 2;
    ASSERT_TRUE(system.RequestPathTraceSettings(path, [&path_first](auto result)
    {
        path_first = result;
    }));
    path.samples_per_dispatch = 3;
    ASSERT_TRUE(system.RequestPathTraceSettings(path, [&path_last](auto result)
    {
        path_last = result;
    }));

    std::optional<render::ScreenSpaceAoSettingsApplyResult> ao_first;
    std::optional<render::ScreenSpaceAoSettingsApplyResult> ao_last;
    auto ao = system.GetRequestedScreenSpaceAoSettings();
    ao.radius = 0.8f;
    ASSERT_TRUE(system.RequestScreenSpaceAoSettings(ao, [&ao_first](auto result)
    {
        ao_first = result;
    }));
    ao.radius = 0.9f;
    ASSERT_TRUE(system.RequestScreenSpaceAoSettings(ao, [&ao_last](auto result)
    {
        ao_last = result;
    }));

    std::optional<render::TemporalAaSettingsApplyResult> taa_first;
    std::optional<render::TemporalAaSettingsApplyResult> taa_last;
    auto taa = system.GetRequestedTemporalAaSettings();
    taa.enabled = false;
    ASSERT_TRUE(system.RequestTemporalAaSettings(taa, [&taa_first](auto result)
    {
        taa_first = result;
    }));
    taa.enabled = true;
    taa.history_weight = 0.85f;
    ASSERT_TRUE(system.RequestTemporalAaSettings(taa, [&taa_last](auto result)
    {
        taa_last = result;
    }));

    std::optional<render::HeightFogSettingsApplyResult> fog_first;
    std::optional<render::HeightFogSettingsApplyResult> fog_last;
    auto fog = system.GetRequestedHeightFogSettings();
    fog.enabled = true;
    fog.density = 0.05f;
    ASSERT_TRUE(system.RequestHeightFogSettings(fog, [&fog_first](auto result)
    {
        fog_first = result;
    }));
    fog.density = 0.1f;
    ASSERT_TRUE(system.RequestHeightFogSettings(fog, [&fog_last](auto result)
    {
        fog_last = result;
    }));

    ASSERT_TRUE(path_first.has_value());
    ASSERT_TRUE(ao_first.has_value());
    ASSERT_TRUE(taa_first.has_value());
    ASSERT_TRUE(fog_first.has_value());
    EXPECT_EQ(path_first->outcome, render::RenderSettingsApplyOutcome::Superseded);
    EXPECT_EQ(ao_first->outcome, render::RenderSettingsApplyOutcome::Superseded);
    EXPECT_EQ(taa_first->outcome, render::RenderSettingsApplyOutcome::Superseded);
    EXPECT_EQ(fog_first->outcome, render::RenderSettingsApplyOutcome::Superseded);
    EXPECT_FALSE(path_last.has_value());
    EXPECT_FALSE(ao_last.has_value());
    EXPECT_FALSE(taa_last.has_value());
    EXPECT_FALSE(fog_last.has_value());

    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(path_last.has_value());
    ASSERT_TRUE(ao_last.has_value());
    ASSERT_TRUE(taa_last.has_value());
    ASSERT_TRUE(fog_last.has_value());
    EXPECT_EQ(path_last->outcome, render::RenderSettingsApplyOutcome::Applied);
    EXPECT_EQ(path_last->active_settings.samples_per_dispatch, 3u);
    EXPECT_EQ(ao_last->outcome, render::RenderSettingsApplyOutcome::Applied);
    EXPECT_FLOAT_EQ(ao_last->active_settings.radius, 0.9f);
    EXPECT_EQ(taa_last->outcome, render::RenderSettingsApplyOutcome::Applied);
    EXPECT_FLOAT_EQ(taa_last->active_settings.history_weight, 0.85f);
    EXPECT_EQ(fog_last->outcome, render::RenderSettingsApplyOutcome::Applied);
    EXPECT_FLOAT_EQ(fog_last->active_settings.density, 0.1f);
    ASSERT_TRUE(system.EndFrame());

    std::optional<render::TemporalAaSettingsApplyResult> cancelled;
    taa.enabled = false;
    ASSERT_TRUE(system.RequestTemporalAaSettings(taa, [&cancelled](auto result)
    {
        cancelled = result;
    }));
    system.Shutdown();
    ASSERT_TRUE(cancelled.has_value());
    EXPECT_EQ(cancelled->outcome, render::RenderSettingsApplyOutcome::Cancelled);
    EXPECT_FALSE(system.HasSceneRenderer());
}

TEST(RenderSystemLifecycleTest, RollsBackWhenARequiredCollaboratorFails)
{
    const auto probe = std::make_shared<BackendProbe>();
    probe->fail_uniform_mapping = true;
    InitFixtures fixtures;
    render::RenderSystem system;
    const render::RenderSystemInitResult result = system.Initialize(
        fixtures.Info([probe](GraphicsAPIType)
                      { return std::make_unique<FakeBackend>(probe); }));

    EXPECT_FALSE(result);
    EXPECT_NE(result.diagnostic.find("frame uniform allocator"), std::string::npos);
    EXPECT_EQ(system.GetLifecycleState(), render::RenderSystemLifecycleState::Uninitialized);
    EXPECT_EQ(probe->cleanup_count, 1);
    EXPECT_NE(std::find(probe->events.begin(), probe->events.end(), "backend_cleanup"),
              probe->events.end());
}

TEST(RenderSystemLifecycleTest, KeepsSourceSinkAddressesStableAcrossRetry)
{
    const auto probe = std::make_shared<BackendProbe>();
    probe->fail_uniform_mapping = true;
    InitFixtures fixtures;
    render::RenderSystem system;
    auto *const renderable_sink = system.GetRenderableSourceSink();
    auto *const light_sink = system.GetLightSourceSink();
    auto *const camera_sink = system.GetCameraSourceSink();
    auto *const environment_sink = system.GetEnvironmentSourceSink();

    EXPECT_FALSE(system.Initialize(
        fixtures.Info([probe](GraphicsAPIType)
                      { return std::make_unique<FakeBackend>(probe); })));
    EXPECT_EQ(system.GetRenderableSourceSink(), renderable_sink);
    EXPECT_EQ(system.GetLightSourceSink(), light_sink);
    EXPECT_EQ(system.GetCameraSourceSink(), camera_sink);
    EXPECT_EQ(system.GetEnvironmentSourceSink(), environment_sink);

    probe->fail_uniform_mapping = false;
    ASSERT_TRUE(system.Initialize(
        fixtures.Info([probe](GraphicsAPIType)
                      { return std::make_unique<FakeBackend>(probe); })));
    EXPECT_EQ(system.GetRenderableSourceSink(), renderable_sink);
    EXPECT_EQ(system.GetLightSourceSink(), light_sink);
    EXPECT_EQ(system.GetCameraSourceSink(), camera_sink);
    EXPECT_EQ(system.GetEnvironmentSourceSink(), environment_sink);
    system.Shutdown();
}

TEST(RenderSystemLifecycleTest, UnwindsBackendFrameWhenNoRecorderIsAvailable)
{
    const auto probe = std::make_shared<BackendProbe>();
    probe->missing_command_recorder = true;
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(
        fixtures.Info([probe](GraphicsAPIType)
                      { return std::make_unique<FakeBackend>(probe); })));

    EXPECT_FALSE(system.BeginFrame(1.0f / 60.0f));
    EXPECT_EQ(system.GetLifecycleState(), render::RenderSystemLifecycleState::Ready);
    EXPECT_FALSE(system.EndFrame());
    EXPECT_EQ(std::count(probe->events.begin(), probe->events.end(), "begin_frame"), 1);
    EXPECT_EQ(std::count(probe->events.begin(), probe->events.end(), "end_frame"), 1);
    system.Shutdown();
}

TEST(RenderSystemLifecycleTest, RendererTargetInitializationRollsBackPartialOwnership)
{
    const auto probe = std::make_shared<BackendProbe>();
    probe->fail_render_target_after = 3;
    InitFixtures fixtures;
    render::RenderSystem system;
    const render::RenderSystemInitResult result = system.Initialize(
        fixtures.Info([probe](GraphicsAPIType)
                      { return std::make_unique<FakeBackend>(probe); }));

    EXPECT_FALSE(result);
    EXPECT_EQ(probe->render_target_destroy_count, 3);
    EXPECT_EQ(probe->cleanup_count, 1);
    const auto destroy_it =
        std::find(probe->events.begin(), probe->events.end(), "destroy_target");
    const auto cleanup_it =
        std::find(probe->events.begin(), probe->events.end(), "backend_cleanup");
    ASSERT_NE(destroy_it, probe->events.end());
    ASSERT_NE(cleanup_it, probe->events.end());
    EXPECT_LT(destroy_it, cleanup_it);
}

TEST(RenderSystemLifecycleTest, FullscreenMeshSurvivesSamplerRetryFailure)
{
    const auto probe = std::make_shared<BackendProbe>();
    probe->fail_sampler_creation = true;
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(
        fixtures.Info([probe](GraphicsAPIType)
                       { return std::make_unique<FakeBackend>(probe); })));

    ASSERT_TRUE(system.RequestTemporalAaSettings({false, 0.9f}));
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    // A failed required lighting producer blocks the frame's output.
    EXPECT_FALSE(system.EndFrame());
    system.Shutdown();

    // The normal frame asks for the fullscreen pair from both deferred
    // lighting and tone mapping. A failed sampler must not recreate the mesh.
    EXPECT_EQ(probe->mesh_create_count, 1);
    EXPECT_EQ(probe->mesh_destroy_count, 1);
    EXPECT_EQ(probe->sampler_destroy_count, 0);
}

TEST(RenderSystemLifecycleTest, FullscreenSamplerSurvivesMeshRetryFailure)
{
    const auto probe = std::make_shared<BackendProbe>();
    probe->fail_mesh_creation = true;
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(
        fixtures.Info([probe](GraphicsAPIType)
                       { return std::make_unique<FakeBackend>(probe); })));

    ASSERT_TRUE(system.RequestTemporalAaSettings({false, 0.9f}));
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    // A failed required lighting producer blocks the frame's output.
    EXPECT_FALSE(system.EndFrame());
    system.Shutdown();

    // The mesh failure is retried by both consumers, but the successful
    // sampler remains the renderer-owned resource for cleanup.
    EXPECT_EQ(probe->sampler_create_count, 1);
    EXPECT_EQ(probe->sampler_destroy_count, 1);
}

TEST(DeferredRendererTest, OwnsTargetLifetimeAndCleanupIsIdempotent)
{
    const auto probe = std::make_shared<BackendProbe>();
    FakeBackend backend(probe);
    render::MaterialSystem materials;
    const auto prepared_assets = BuildPreparedCatalog();
    ASSERT_NE(prepared_assets, nullptr);
    render::RenderResourceResolver resolver(backend, *prepared_assets);
    render::DeferredRenderer renderer;

    ASSERT_TRUE(renderer.Initialize({backend, resolver, materials, *prepared_assets, true, true, prepared_assets->GetSelectedPipeline(), 1}, 320, 200));
    EXPECT_TRUE(renderer.IsFramePlanValid());
    renderer.Cleanup();
    renderer.Cleanup();

    EXPECT_EQ(probe->render_target_destroy_count,
              static_cast<int>(probe->targets.size()));
    EXPECT_EQ(probe->cleanup_count, 0);
    resolver.Cleanup();
}

TEST(DeferredRendererTest, ReusesDirectionalShadowWhenCameraStaysInsideEffectiveFit)
{
    const auto probe = std::make_shared<BackendProbe>();
    FakeBackend backend(probe);
    render::MaterialSystem materials;
    const auto prepared_assets = BuildPreparedCatalog();
    ASSERT_NE(prepared_assets, nullptr);
    render::RenderResourceResolver resolver(backend, *prepared_assets);
    render::DeferredRenderer renderer;
    ASSERT_TRUE(renderer.Initialize({backend, resolver, materials, *prepared_assets, true, true, prepared_assets->GetSelectedPipeline(), 1}, 320, 200));

    render::RenderWorld render_world;
    render::MeshProxyDesc proxy{};
    proxy.world_bounds = {{-10.0f, -10.0f, -10.0f}, {10.0f, 10.0f, 10.0f}};
    proxy.flags.visible = true;
    proxy.flags.casts_shadow = true;
    render_world.EnqueueCreate(proxy);
    render_world.ApplyPendingCommands();

    render::FrameContext frame_context;
    frame_context.Initialize(backend, 1024 * 1024);
    const Vector3f light_direction{0.0f, -1.0f, 0.0f};
    const auto first = RecordDirectionalShadowCacheFrame(
        renderer, backend, frame_context, render_world, 1, {0.0f, 0.0f, 2.0f}, light_direction);
    // The Editor submits the current viewport extent every UI frame. Repeating
    // an unchanged request must not invalidate the shadow cache.
    renderer.RequestExtent(320, 200);
    const auto second = RecordDirectionalShadowCacheFrame(
        renderer, backend, frame_context, render_world, 2, {1.0f, 0.0f, 2.0f}, light_direction);

    EXPECT_EQ(first.shadow_cache_hits, 0U);
    EXPECT_EQ(first.shadow_cache_misses, 1U);
    EXPECT_EQ(second.shadow_cache_hits, 1U);
    EXPECT_EQ(second.shadow_cache_misses, 0U);

    frame_context.Cleanup();
    renderer.Cleanup();
    resolver.Cleanup();
}

TEST(DeferredRendererTest, InvalidatesDirectionalShadowWhenCameraLeavesEffectiveFit)
{
    const auto probe = std::make_shared<BackendProbe>();
    FakeBackend backend(probe);
    render::MaterialSystem materials;
    const auto prepared_assets = BuildPreparedCatalog();
    ASSERT_NE(prepared_assets, nullptr);
    render::RenderResourceResolver resolver(backend, *prepared_assets);
    render::DeferredRenderer renderer;
    ASSERT_TRUE(renderer.Initialize({backend, resolver, materials, *prepared_assets, true, true, prepared_assets->GetSelectedPipeline(), 1}, 320, 200));

    render::RenderWorld render_world;
    render::MeshProxyDesc proxy{};
    proxy.world_bounds = {{-10.0f, -10.0f, -10.0f}, {10.0f, 10.0f, 10.0f}};
    proxy.flags.visible = true;
    proxy.flags.casts_shadow = true;
    render_world.EnqueueCreate(proxy);
    render_world.ApplyPendingCommands();

    render::FrameContext frame_context;
    frame_context.Initialize(backend, 1024 * 1024);
    const Vector3f light_direction{0.0f, -1.0f, 0.0f};
    RecordDirectionalShadowCacheFrame(
        renderer, backend, frame_context, render_world, 1, {0.0f, 0.0f, 2.0f}, light_direction);
    const auto moved_outside = RecordDirectionalShadowCacheFrame(
        renderer, backend, frame_context, render_world, 2, {40.0f, 0.0f, 2.0f}, light_direction);

    EXPECT_EQ(moved_outside.shadow_cache_hits, 0U);
    EXPECT_EQ(moved_outside.shadow_cache_misses, 1U);

    frame_context.Cleanup();
    renderer.Cleanup();
    resolver.Cleanup();
}

TEST(DeferredRendererTest, InvalidatesDirectionalShadowWhenLightOrCasterChanges)
{
    const auto probe = std::make_shared<BackendProbe>();
    FakeBackend backend(probe);
    render::MaterialSystem materials;
    const auto prepared_assets = BuildPreparedCatalog();
    ASSERT_NE(prepared_assets, nullptr);
    render::RenderResourceResolver resolver(backend, *prepared_assets);
    render::DeferredRenderer renderer;
    ASSERT_TRUE(renderer.Initialize({backend, resolver, materials, *prepared_assets, true, true, prepared_assets->GetSelectedPipeline(), 1}, 320, 200));

    render::RenderWorld render_world;
    render::MeshProxyDesc proxy{};
    proxy.world_bounds = {{-10.0f, -10.0f, -10.0f}, {10.0f, 10.0f, 10.0f}};
    proxy.flags.visible = true;
    proxy.flags.casts_shadow = true;
    const render::RenderableHandle proxy_handle = render_world.EnqueueCreate(proxy);
    render_world.ApplyPendingCommands();

    render::FrameContext frame_context;
    frame_context.Initialize(backend, 1024 * 1024);
    const Vector3f initial_direction{0.0f, -1.0f, 0.0f};
    const auto first = RecordDirectionalShadowCacheFrame(
        renderer, backend, frame_context, render_world, 1, {0.0f, 0.0f, 2.0f}, initial_direction);
    const auto light_changed = RecordDirectionalShadowCacheFrame(
        renderer, backend, frame_context, render_world, 2, {0.0f, 0.0f, 2.0f},
        {1.0f, -1.0f, 0.0f});

    proxy.world_bounds = {{-20.0f, -10.0f, -10.0f}, {10.0f, 10.0f, 10.0f}};
    ASSERT_TRUE(render_world.EnqueueUpdate(proxy_handle, proxy));
    render_world.ApplyPendingCommands();
    const auto caster_changed = RecordDirectionalShadowCacheFrame(
        renderer, backend, frame_context, render_world, 3, {0.0f, 0.0f, 2.0f},
        {1.0f, -1.0f, 0.0f});

    EXPECT_EQ(first.shadow_cache_misses, 1U);
    EXPECT_EQ(light_changed.shadow_cache_hits, 0U);
    EXPECT_EQ(light_changed.shadow_cache_misses, 1U);
    EXPECT_EQ(caster_changed.shadow_cache_hits, 0U);
    EXPECT_EQ(caster_changed.shadow_cache_misses, 1U);

    frame_context.Cleanup();
    renderer.Cleanup();
    resolver.Cleanup();
}

TEST(RenderSystemLifecycleTest, WithholdsFailedGraphViewsFromFallbackPresentationAndRecovers)
{
    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(fixtures.Info([probe](GraphicsAPIType) {
        return std::make_unique<FakeBackend>(probe);
    })));
    probe->fail_pipeline_binding = true;
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    EXPECT_FALSE(system.GetSceneRenderTargetView().IsValid());
    EXPECT_FALSE(system.GetDebugRenderTargetView().IsValid());
    EXPECT_FALSE(system.ExecuteEditorCompositePass([] {}));
    EXPECT_FALSE(system.EndFrame());
    const auto failed = system.GetMetrics().profile;
    EXPECT_EQ(failed.graph_pass_outcomes[static_cast<size_t>(render::RenderProfilePass::ToneMap)], render::RenderGraphPassOutcome::SkippedDependency);
    EXPECT_TRUE(failed.last_required_graph_failure.valid);
    EXPECT_EQ(failed.last_required_graph_failure.pass_outcomes[static_cast<size_t>(render::RenderProfilePass::ToneMap)], render::RenderGraphPassOutcome::SkippedDependency);
    probe->fail_pipeline_binding = false;
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    EXPECT_TRUE(system.GetSceneRenderTargetView().IsValid());
    EXPECT_TRUE(system.ExecuteEditorCompositePass([] {}));
    EXPECT_TRUE(system.EndFrame());
    EXPECT_EQ(system.GetMetrics().profile.graph_pass_outcomes[static_cast<size_t>(render::RenderProfilePass::ToneMap)], render::RenderGraphPassOutcome::Executed);
    system.Shutdown();
}

TEST(RenderSystemLifecycleTest, CharacterizesFrameCaptureResizeEditorAndTeardownOrder)
{
    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(
        fixtures.Info([probe](GraphicsAPIType)
                      { return std::make_unique<FakeBackend>(probe); })));
    EXPECT_EQ(system.GetLifecycleState(), render::RenderSystemLifecycleState::Ready);

    bool capture_completed = false;
    ASSERT_TRUE(system.GetRenderCaptureService()->RequestCapture(
        {render::CaptureView::SceneColor},
        [&capture_completed](render::CaptureResult result)
        { capture_completed = result.IsSuccess(); }));

    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    EXPECT_EQ(system.GetLifecycleState(), render::RenderSystemLifecycleState::FrameActive);
    EXPECT_FALSE(system.BeginFrame(1.0f / 60.0f));

    bool editor_recorded = false;
    EXPECT_TRUE(system.ExecuteEditorCompositePass(
        [&editor_recorded]
        {
            editor_recorded = true;
        }));
    EXPECT_TRUE(editor_recorded);
    EXPECT_FALSE(system.ExecuteEditorCompositePass([] {}));
    ASSERT_TRUE(system.EndFrame());
    EXPECT_EQ(system.GetLifecycleState(), render::RenderSystemLifecycleState::Ready);
    EXPECT_TRUE(capture_completed);
    EXPECT_EQ(probe->readback_count, 1);

    const std::vector<std::string> expected_targets{
        "target:GBuffer", "target:DirectionalShadow", "target:SpotShadow", "target:PointShadow",
        // SceneHdr is deliberately absent: its contents never survive the frame,
        // so it is a transient the Graphics-owned pool allocates rather than one
        // of the persistent named targets.
        "target:TemporalHistory", "target:SceneColor"};
    std::vector<std::string> actual_targets;
    for (const std::string &event : probe->events)
    {
        if (event.rfind("target:", 0) == 0)
        {
            actual_targets.push_back(event);
        }
    }
    EXPECT_EQ(actual_targets, expected_targets);

    const graphics::RenderTargetView view_before_resize = system.GetSceneRenderTargetView();
    ASSERT_TRUE(view_before_resize.IsValid());
    system.RequestSceneRenderTargetExtent(640, 360);
    const int waits_before_resize = probe->wait_idle_count;
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(system.EndFrame());
    EXPECT_GT(probe->wait_idle_count, waits_before_resize);
    // Two initializations: find the resized SceneColor target by its extent,
    // since target creation order is an implementation detail of the fixture.
    const auto resized_scene_color = std::find_if(
        probe->targets.begin(), probe->targets.end(), [](const TargetRecord &target)
        { return target.name == "SceneColor" && target.width == 640u && target.height == 360u; });
    ASSERT_NE(resized_scene_color, probe->targets.end());
    // SceneHdr is taken from the pool once per frame and returned after the
    // sweep, so the transient path is exercised rather than merely present.
    EXPECT_EQ(std::count(probe->events.begin(), probe->events.end(), "transient_acquire"),
              std::count(probe->events.begin(), probe->events.end(), "transient_release"));

    const graphics::RenderTargetView view_after_resize = system.GetSceneRenderTargetView();
    ASSERT_TRUE(view_after_resize.IsValid());
    EXPECT_EQ(view_after_resize.width, 640u);
    EXPECT_EQ(view_after_resize.height, 360u);
    EXPECT_NE(view_before_resize.native_image_view, view_after_resize.native_image_view);
    // The old value is borrowed and must not be reused after the extent change;
    // the Editor reacquires the replacement view on its next draw.

    system.Shutdown();
    EXPECT_EQ(system.GetLifecycleState(), render::RenderSystemLifecycleState::ShutDown);
    EXPECT_EQ(probe->cleanup_count, 1);
    const auto wait_it = std::find(probe->events.begin(), probe->events.end(), "wait_idle");
    const auto cleanup_it =
        std::find(probe->events.begin(), probe->events.end(), "backend_cleanup");
    ASSERT_NE(wait_it, probe->events.end());
    ASSERT_NE(cleanup_it, probe->events.end());
    EXPECT_LT(wait_it, cleanup_it);
    EXPECT_EQ(probe->render_target_destroy_count,
              static_cast<int>(probe->targets.size()));
    const auto last_destroy_it =
        std::find(probe->events.rbegin(), probe->events.rend(), "destroy_target");
    ASSERT_NE(last_destroy_it, probe->events.rend());
    EXPECT_LT(last_destroy_it.base() - 1, cleanup_it);

    EXPECT_EQ(probe->pipeline_create_count, probe->pipeline_destroy_count);
    EXPECT_EQ(probe->mesh_create_count, probe->mesh_destroy_count);
    EXPECT_EQ(probe->sampler_create_count, probe->sampler_destroy_count);
    for (const char *event_name : {"destroy_pipeline", "destroy_mesh", "destroy_sampler"})
    {
        const auto last_destroy =
            std::find(probe->events.rbegin(), probe->events.rend(), event_name);
        ASSERT_NE(last_destroy, probe->events.rend()) << event_name;
        EXPECT_LT(last_destroy.base() - 1, cleanup_it) << event_name;
    }
}

TEST(RenderSystemEnvironmentTest, ResolvesReadyAssetIDsAndReusesDerivedBindings)
{
    auto texture_resource = std::make_shared<asset::TextureResource>();
    texture_resource->data->width = 4;
    texture_resource->data->height = 2;
    texture_resource->data->format = TextureFormat::TEXTURE_FORMAT_RGBA16F;
    texture_resource->data->pixels.resize(4 * 2 * 4 * sizeof(uint16_t), 0);

    asset::AssetRegisterInfo texture_info{};
    texture_info.resource = texture_resource;
    texture_info.path = "render_system_environment_test.texture";
    texture_info.name = "RenderSystemEnvironmentTest";
    texture_info.type = asset::AssetType::KPAT_Texture;
    asset::AssetManager &asset_manager = asset::AssetManager::GetInstance();
    const asset::AssetID texture_id = asset_manager.RegisterAsset(texture_info);
    ASSERT_TRUE(texture_id.IsValid());

    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    fixtures.extra_textures.push_back(texture_id);
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(
        fixtures.Info([probe](GraphicsAPIType)
                      { return std::make_unique<FakeBackend>(probe); })));

    const render::EnvironmentSourceDesc first_source{texture_id, 1.0f};
    const auto first = system.GetEnvironmentSourceSink()->EnqueueCreate(first_source);
    ASSERT_TRUE(first.IsValid());
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(system.EndFrame());
    const int first_frame_texture_creates = probe->texture_create_count;
    EXPECT_GT(first_frame_texture_creates, 0);

    ASSERT_TRUE(system.GetEnvironmentSourceSink()->EnqueueDestroy(first));
    const render::EnvironmentSourceDesc second_source{texture_id, 2.0f};
    const auto second = system.GetEnvironmentSourceSink()->EnqueueCreate(second_source);
    ASSERT_TRUE(second.IsValid());
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(system.EndFrame());
    EXPECT_EQ(probe->texture_create_count, first_frame_texture_creates);

    ASSERT_TRUE(system.GetEnvironmentSourceSink()->EnqueueDestroy(second));
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(system.EndFrame());
    system.Shutdown();
    asset_manager.UnRegisterAsset(texture_id);
}

TEST(RenderSystemEnvironmentTest, RetainsBaselineAcrossTypedResolutionFailures)
{
    asset::AssetManager &asset_manager = asset::AssetManager::GetInstance();
    const asset::AssetID wrong_format_id = RegisterEnvironmentTexture(
        "render_system_environment_wrong_format.texture",
        TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB);
    const asset::AssetID malformed_id = RegisterEnvironmentTexture(
        "render_system_environment_malformed.texture",
        TextureFormat::TEXTURE_FORMAT_RGBA16F, true);
    const asset::AssetID valid_id = RegisterEnvironmentTexture(
        "render_system_environment_backend_failure.texture",
        TextureFormat::TEXTURE_FORMAT_RGBA16F);
    ASSERT_TRUE(wrong_format_id.IsValid());
    ASSERT_TRUE(malformed_id.IsValid());
    ASSERT_TRUE(valid_id.IsValid());

    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    fixtures.extra_textures = {wrong_format_id, malformed_id, valid_id};
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(
        fixtures.Info([probe](GraphicsAPIType)
                      { return std::make_unique<FakeBackend>(probe); })));

    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(system.EndFrame());
    ASSERT_FALSE(probe->environment_binding_snapshots.empty());
    const auto baseline = probe->environment_binding_snapshots.back();

    const auto wrong_format = system.GetEnvironmentSourceSink()->EnqueueCreate(
        {wrong_format_id, 1.0f});
    ASSERT_TRUE(wrong_format.IsValid());
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(system.EndFrame());
    EXPECT_EQ(probe->environment_binding_snapshots.back(), baseline);

    const std::vector<kpengine::program::LogEntry> logs_before_repeat =
        kpengine::LogSystem{}.GetLogSnapshot();
    const std::size_t unresolved_diagnostics = std::count_if(
        logs_before_repeat.begin(), logs_before_repeat.end(),
        [](const kpengine::program::LogEntry &entry)
        {
            return entry.name == "RenderLog" &&
                   entry.message ==
                       "Level environment source could not be resolved; retaining baseline";
        });
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(system.EndFrame());
    const std::vector<kpengine::program::LogEntry> logs_after_repeat =
        kpengine::LogSystem{}.GetLogSnapshot();
    const std::size_t repeated_unresolved_diagnostics = std::count_if(
        logs_after_repeat.begin(), logs_after_repeat.end(),
        [](const kpengine::program::LogEntry &entry)
        {
            return entry.name == "RenderLog" &&
                   entry.message ==
                       "Level environment source could not be resolved; retaining baseline";
        });
    EXPECT_EQ(repeated_unresolved_diagnostics, unresolved_diagnostics);

    ASSERT_TRUE(system.GetEnvironmentSourceSink()->EnqueueDestroy(wrong_format));
    const auto malformed = system.GetEnvironmentSourceSink()->EnqueueCreate(
        {malformed_id, 1.0f});
    ASSERT_TRUE(malformed.IsValid());
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(system.EndFrame());
    EXPECT_EQ(probe->environment_binding_snapshots.back(), baseline);

    ASSERT_TRUE(system.GetEnvironmentSourceSink()->EnqueueDestroy(malformed));
    probe->fail_texture_creation = true;
    const auto backend_failure = system.GetEnvironmentSourceSink()->EnqueueCreate(
        {valid_id, 1.0f});
    ASSERT_TRUE(backend_failure.IsValid());
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(system.EndFrame());
    EXPECT_EQ(probe->environment_binding_snapshots.back(), baseline);
    EXPECT_GT(probe->texture_create_count, 0);

    system.Shutdown();
    asset_manager.UnRegisterAsset(wrong_format_id);
    asset_manager.UnRegisterAsset(malformed_id);
    asset_manager.UnRegisterAsset(valid_id);
}

TEST(RenderSystemEnvironmentTest, KeepsBaselineWhenLevelSourceFails)
{
    asset::AssetManager &asset_manager = asset::AssetManager::GetInstance();
    const asset::AssetID invalid_id = RegisterEnvironmentTexture(
        "render_system_environment_bootstrap_invalid.texture",
        TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB);
    ASSERT_TRUE(invalid_id.IsValid());

    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(
        fixtures.Info([probe](GraphicsAPIType) { return std::make_unique<FakeBackend>(probe); })));

    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(system.EndFrame());
    ASSERT_FALSE(probe->environment_binding_snapshots.empty());
    const auto baseline = probe->environment_binding_snapshots.back();

    const auto invalid = system.GetEnvironmentSourceSink()->EnqueueCreate({invalid_id, 1.0f});
    ASSERT_TRUE(invalid.IsValid());
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(system.EndFrame());
    EXPECT_EQ(probe->environment_binding_snapshots.back(), baseline);

    system.Shutdown();
    asset_manager.UnRegisterAsset(invalid_id);
}

TEST(RenderSystemEnvironmentTest, PublishesEnvironmentBindingsAtomicallyAndRestoresBaseline)
{
    asset::AssetManager &asset_manager = asset::AssetManager::GetInstance();
    const asset::AssetID texture_id = RegisterEnvironmentTexture(
        "render_system_environment_atomic.texture", TextureFormat::TEXTURE_FORMAT_RGBA16F);
    ASSERT_TRUE(texture_id.IsValid());

    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    fixtures.extra_textures.push_back(texture_id);
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(
        fixtures.Info([probe](GraphicsAPIType)
                      { return std::make_unique<FakeBackend>(probe); })));

    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(system.EndFrame());
    ASSERT_FALSE(probe->environment_binding_snapshots.empty());
    const auto baseline = probe->environment_binding_snapshots.back();

    const auto source = system.GetEnvironmentSourceSink()->EnqueueCreate({texture_id, 2.0f});
    ASSERT_TRUE(source.IsValid());
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(system.EndFrame());
    ASSERT_FALSE(probe->environment_binding_snapshots.empty());
    const auto resolved = probe->environment_binding_snapshots.back();
    EXPECT_NE(resolved, baseline);
    EXPECT_TRUE(std::all_of(resolved.begin(), resolved.end(),
                            [](uint32_t id) { return id != KPENGINE_NULL_HANDLE; }));

    ASSERT_TRUE(system.GetEnvironmentSourceSink()->EnqueueDestroy(source));
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(system.EndFrame());
    EXPECT_EQ(probe->environment_binding_snapshots.back(), baseline);

    system.Shutdown();
    asset_manager.UnRegisterAsset(texture_id);
}

TEST(RenderSystemEnvironmentTest, ClearsEnvironmentSourceHandlesDuringShutdown)
{
    const asset::AssetID texture_id = RegisterEnvironmentTexture(
        "render_system_environment_shutdown.texture", TextureFormat::TEXTURE_FORMAT_RGBA16F);
    ASSERT_TRUE(texture_id.IsValid());

    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(
        fixtures.Info([probe](GraphicsAPIType)
                      { return std::make_unique<FakeBackend>(probe); })));

    const auto handle =
        system.GetEnvironmentSourceSink()->EnqueueCreate({texture_id, 1.0f});
    ASSERT_TRUE(handle.IsValid());
    system.Shutdown();

    EXPECT_FALSE(system.GetEnvironmentSourceSink()->EnqueueDestroy(handle));
    const auto replacement =
        system.GetEnvironmentSourceSink()->EnqueueCreate({texture_id, 1.0f});
    ASSERT_TRUE(replacement.IsValid());
    EXPECT_FALSE(replacement == handle);
    EXPECT_TRUE(system.GetEnvironmentSourceSink()->EnqueueDestroy(replacement));
    asset::AssetManager::GetInstance().UnRegisterAsset(texture_id);
}

TEST(WaterTankPassTest, PublishesOnlyCompletedSubmittedSteps)
{
    using namespace kpengine::render;
    auto build = BuildPreparedAssetRecords({}, false, false);
    // The fake backend uses one prepared vertex/fragment pair for every fullscreen program.
    const auto program = build.built_ins[static_cast<size_t>(BuiltInRenderAsset::ToneMapProgram)];
    asset::AssetRegisterInfo loaded{};
    std::string error;
    ASSERT_TRUE(asset::LoadPipelineAsset(GetAssetDirectory() + "pipeline/water.renderpipeline", loaded, &error)) << error;
    const auto source = std::dynamic_pointer_cast<asset::PipelineResource>(loaded.resource);
    ASSERT_TRUE(source);
    const auto prepared = resource::PreparePipelineBundle(source->bundle,
        {{"water_step", program.Pack(), {}}, {"water_surface", program.Pack(), {}}});
    ASSERT_TRUE(prepared);
    build.selected_pipeline = {90, 1, asset::AssetType::KPAT_RenderPipeline};
    build.pipelines.push_back({build.selected_pipeline, prepared.artifact, {program, program}});
    const auto assets = PreparedRenderAssetCatalog::Create(std::move(build), error);
    ASSERT_TRUE(assets) << error;

    const auto probe = std::make_shared<BackendProbe>();
    FakeBackend backend(probe);
    WaterTankPass pass;
    ASSERT_TRUE(pass.PrepareResources(backend, *assets, *prepared.artifact));
    ASSERT_NE(pass.History(), pass.Output());
    ASSERT_NE(pass.Scratch(), pass.Output());
    ASSERT_NE(pass.History(), pass.Scratch());
    FullscreenPassResources fullscreen;
    ASSERT_TRUE(fullscreen.Initialize(backend));
    RendererFrameTargets targets;
    targets.Initialize(backend, 320, 200);
    const auto *color = targets.GetTarget(RenderTargetName::SceneColor);
    ASSERT_NE(color, nullptr);
    auto &recorder = *backend.GetCommandRecorder();
    FrameContext frame;
    frame.Initialize(backend, 4096);
    constexpr float dt = 1.0f / 120.0f;
    const auto check_step = [&](const RenderTarget &input, float time, bool reset)
    {
        ASSERT_FALSE(probe->resource_binding_snapshots.empty());
        const auto &bindings = probe->resource_binding_snapshots.back().bindings;
        ASSERT_EQ(bindings.size(), 2u);
        EXPECT_EQ(std::get<graphics::SampledTextureBinding>(bindings.front()).texture,
                  input.GetColorAttachmentTexture(0));
        const auto &uniform = std::get<graphics::UniformBufferBinding>(bindings.back());
        ASSERT_EQ(uniform.range, 3 * sizeof(Vector4f));
        const auto *bytes = static_cast<const std::byte *>(
            backend.MapUniformBuffer(uniform.buffer, frame.GetUniformCapacity()));
        Vector4f sim;
        std::memcpy(&sim, bytes + uniform.offset, sizeof(sim));
        EXPECT_FLOAT_EQ(sim.x_, time);
        EXPECT_FLOAT_EQ(sim.y_, dt);
        EXPECT_FLOAT_EQ(sim.z_, reset ? 1.0f : 0.0f);
        EXPECT_FLOAT_EQ(sim.w_, 192.0f);
    };

    frame.Begin(0, {.delta_seconds = 0.1f}, {320, 200});
    ASSERT_TRUE(pass.RecordStep(frame, *pass.History(), fullscreen, recorder, false));
    pass.CommitSubmittedFrame(true);
    EXPECT_FALSE(pass.HistoryValid());
    frame.End();

    uint64_t frame_id = 0;
    unsigned accepted_steps = 0;
    for (bool submitted : {false, true, false, true})
    {
        frame.Begin(0, {.frame_number = ++frame_id, .delta_seconds = 0.1f}, {320, 200});
        auto *history = pass.History();
        auto *output = pass.Output();
        ASSERT_TRUE(pass.RecordStep(frame, *history, fullscreen, recorder, false));
        check_step(*history, (accepted_steps + 1) * dt, accepted_steps == 0);
        ASSERT_TRUE(pass.RecordStep(frame, *pass.Scratch(), fullscreen, recorder, true));
        check_step(*pass.Scratch(), (accepted_steps + 2) * dt, false);
        ASSERT_TRUE(pass.RecordSurface(frame, *output, fullscreen, recorder, *color, RenderCamera{}));
        EXPECT_EQ(pass.History(), history);
        pass.CommitSubmittedFrame(submitted);
        if (submitted) accepted_steps += 2;
        EXPECT_EQ(pass.HistoryValid(), accepted_steps != 0);
        EXPECT_EQ(pass.History(), submitted ? output : history);
        EXPECT_EQ(pass.Output(), submitted ? history : output);
        frame.End();
    }
    frame.Cleanup();
    pass.Cleanup(backend);
    fullscreen.Cleanup(backend);
    targets.Cleanup();
}

TEST(TemporalAaPassTest, SubmitsHistoryOnlyAfterAcceptanceAndPassesCurrentReconstructionJitter)
{
    using namespace kpengine::render;
    auto probe = std::make_shared<BackendProbe>();
    FakeBackend backend(probe);
    TemporalAaPass pass;
    const auto assets = BuildPreparedCatalog();
    ASSERT_TRUE(pass.PrepareResources(backend, *assets));
    ASSERT_TRUE(pass.EnsureHistoryTargets(backend, 320, 200));
    FullscreenPassResources fullscreen;
    ASSERT_TRUE(fullscreen.Initialize(backend));
    RendererFrameTargets targets;
    targets.Initialize(backend, 320, 200);
    RenderTarget &gbuffer = *targets.GetTarget(RenderTargetName::GBuffer);
    RenderTarget &hdr = *targets.GetTarget(RenderTargetName::SceneColor);
    FrameContext frame;
    frame.Initialize(backend, 4096);
    frame.Begin(0, {}, {320, 200});
    ASSERT_TRUE(pass.Record(frame, hdr, gbuffer, *pass.HistoryTarget(pass.ReadIndex()), fullscreen, *backend.GetCommandRecorder(),
                            true, {0.01f, -0.02f}, 0.5f));
    EXPECT_FALSE(pass.HistoryValid());
    EXPECT_EQ(pass.ReadIndex(), 0U);
    const auto &bindings = probe->resource_binding_snapshots.back().bindings;
    const auto *uniform = std::get_if<graphics::UniformBufferBinding>(&bindings.back());
    ASSERT_NE(uniform, nullptr);
    Vector4f options;
    const auto *bytes = static_cast<const std::byte *>(
        backend.MapUniformBuffer(uniform->buffer, frame.GetUniformCapacity()));
    std::memcpy(&options, bytes + uniform->offset, sizeof(options));
    EXPECT_NEAR(options.z_, 0.01f, 1e-6f);
    EXPECT_NEAR(options.y_, render::TemporalAaSettings{}.history_weight * 0.5f, 1e-6f);
    EXPECT_NEAR(options.w_, -0.02f, 1e-6f);
    pass.CommitSubmittedFrame(false);
    EXPECT_EQ(pass.ReadIndex(), 0U);
    EXPECT_FALSE(pass.HistoryValid());
    ASSERT_TRUE(pass.Record(frame, hdr, gbuffer, *pass.HistoryTarget(pass.ReadIndex()), fullscreen, *backend.GetCommandRecorder(), true, {}));
    pass.CommitSubmittedFrame(true);
    EXPECT_EQ(pass.ReadIndex(), 1U);
    EXPECT_TRUE(pass.HistoryValid());
    const auto replacement = BuildPreparedCatalog();
    probe->fail_pipeline_creation = true;
    EXPECT_FALSE(pass.PrepareResources(backend, *replacement));
    EXPECT_TRUE(pass.HistoryValid());
    EXPECT_EQ(probe->pipeline_destroy_count, 0);
    probe->fail_pipeline_creation = false;
    ASSERT_TRUE(pass.Record(frame, hdr, gbuffer, *pass.HistoryTarget(pass.ReadIndex()), fullscreen, *backend.GetCommandRecorder(), true, {}));
    pass.Invalidate("camera_cut");
    pass.CommitSubmittedFrame(true);
    EXPECT_EQ(pass.ReadIndex(), 1U);
    EXPECT_FALSE(pass.HistoryValid());
    ASSERT_TRUE(pass.PrepareResources(backend, *BuildPreparedCatalog()));
    EXPECT_STREQ(pass.ResetReason(), "shader_reloaded");
    EXPECT_EQ(probe->pipeline_destroy_count, 1);
    ASSERT_TRUE(pass.Record(frame, hdr, gbuffer, *pass.HistoryTarget(pass.ReadIndex()), fullscreen, *backend.GetCommandRecorder(), true, {}));
    probe->fail_render_target = true;
    EXPECT_FALSE(pass.EnsureHistoryTargets(backend, 640, 400));
    pass.CommitSubmittedFrame(true);
    EXPECT_FALSE(pass.HistoryValid());
    EXPECT_STREQ(pass.ResetReason(), "history_allocation_failed");
    frame.End(); frame.Cleanup();
    pass.Cleanup(backend); fullscreen.Cleanup(backend); targets.Cleanup();
}

TEST(TemporalAaPassTest, StationaryUniformRequiresAcceptedCameraAndGeometry)
{
    using namespace kpengine::render;
    auto probe = std::make_shared<BackendProbe>();
    FakeBackend backend(probe);
    TemporalAaPass pass;
    ASSERT_TRUE(pass.PrepareResources(backend, *BuildPreparedCatalog()));
    ASSERT_TRUE(pass.EnsureHistoryTargets(backend, 320, 200));
    FullscreenPassResources fullscreen;
    ASSERT_TRUE(fullscreen.Initialize(backend));
    RendererFrameTargets targets;
    targets.Initialize(backend, 320, 200);
    FrameContext frame;
    frame.Initialize(backend, 4096);
    frame.Begin(0, {}, {320, 200});
    CameraData camera{};
    auto read_stationary = [&](uint64_t revision, float scale = 1.0f, bool full_history = false)
    {
        EXPECT_TRUE(pass.Record(frame, *targets.GetTarget(RenderTargetName::SceneColor),
            *targets.GetTarget(RenderTargetName::GBuffer), *pass.HistoryTarget(pass.ReadIndex()),
            fullscreen, *backend.GetCommandRecorder(), true, {}, scale, camera, revision, {}, full_history));
        const auto &binding = probe->resource_binding_snapshots.back().bindings.back();
        const auto &uniform = std::get<graphics::UniformBufferBinding>(binding);
        EXPECT_GE(uniform.range, 2 * sizeof(Vector4f));
        Vector4f options, stationary;
        const auto *bytes = static_cast<const std::byte *>(
            backend.MapUniformBuffer(uniform.buffer, frame.GetUniformCapacity()));
        std::memcpy(&options, bytes + uniform.offset, sizeof(options));
        EXPECT_FLOAT_EQ(options.y_, 0.9f * scale);
        std::memcpy(&stationary, bytes + uniform.offset + sizeof(Vector4f), sizeof(stationary));
        return stationary;
    };
    EXPECT_FLOAT_EQ(read_stationary(1).x_, 0.0f);
    pass.CommitSubmittedFrame(true);
    auto stationary = read_stationary(1);
    EXPECT_FLOAT_EQ(stationary.x_, 1.0f);
    EXPECT_FLOAT_EQ(stationary.y_, 0.5f);
    pass.CommitSubmittedFrame(false);
    EXPECT_FLOAT_EQ(read_stationary(1, 0.8f).y_, 0.4f);
    pass.CommitSubmittedFrame(false);
    EXPECT_FLOAT_EQ(read_stationary(1, 0.8f, true).y_, 0.5f);
    pass.CommitSubmittedFrame(false);
    EXPECT_FLOAT_EQ(read_stationary(1).y_, 0.5f);
    pass.CommitSubmittedFrame(true);
    camera.view[3][0] += 0.001f;
    EXPECT_FLOAT_EQ(read_stationary(1).x_, 0.0f);
    pass.CommitSubmittedFrame(false);
    camera.view[3][0] -= 0.001f;
    EXPECT_FLOAT_EQ(read_stationary(2).x_, 0.0f);
    pass.Invalidate("scene_material_or_lighting_change");
    pass.CommitSubmittedFrame(true);
    EXPECT_FLOAT_EQ(read_stationary(1).x_, 0.0f);
    frame.End(); frame.Cleanup();
    pass.Cleanup(backend); fullscreen.Cleanup(backend); targets.Cleanup();
}

TEST(TemporalAaPassTest, RollsBackPartialHistoryAllocationAndRetiresResize)
{
    using namespace kpengine::render;
    auto probe = std::make_shared<BackendProbe>();
    FakeBackend backend(probe);
    TemporalAaPass pass;
    probe->fail_render_target_after = 1;
    EXPECT_FALSE(pass.EnsureHistoryTargets(backend, 320, 200));
    EXPECT_FALSE(pass.HistoryValid());
    EXPECT_EQ(probe->render_target_destroy_count, 1);
    probe->fail_render_target_after = -1;
    ASSERT_TRUE(pass.EnsureHistoryTargets(backend, 320, 200));
    EXPECT_TRUE(pass.HistoryTarget(0)->IsValid());
    EXPECT_TRUE(pass.HistoryTarget(1)->IsValid());
    const auto before_resize = probe->render_target_destroy_count;
    ASSERT_TRUE(pass.EnsureHistoryTargets(backend, 640, 400));
    EXPECT_EQ(probe->render_target_destroy_count, before_resize + 2);
    EXPECT_STREQ(pass.ResetReason(), "extent_changed");
    pass.Cleanup(backend);
    const auto after_cleanup = probe->render_target_destroy_count;
    pass.Cleanup(backend);
    EXPECT_EQ(probe->render_target_destroy_count, after_cleanup);
}

TEST(PathTracingPassTest, PublishesHistoryOnlyAfterSuccessfulSubmission)
{
    kpengine::render::PathTracingPass pass;
    pass.SetActive(true);
    pass.StageFrame(true, 4);
    EXPECT_EQ(pass.SampleCount(), 0U);
    EXPECT_EQ(pass.WriteIndex(), 0U);
    pass.CommitSubmittedFrame(false);
    EXPECT_EQ(pass.SampleCount(), 0U);
    EXPECT_EQ(pass.WriteIndex(), 0U);
    pass.StageFrame(true, 4);
    pass.CommitSubmittedFrame(true);
    EXPECT_EQ(pass.SampleCount(), 4U);
    EXPECT_EQ(pass.WriteIndex(), 1U);
    pass.CommitSubmittedFrame(true);
    EXPECT_EQ(pass.SampleCount(), 4U);
    pass.StageFrame(false, 4);
    pass.CommitSubmittedFrame(true);
    EXPECT_EQ(pass.SampleCount(), 4U);
    EXPECT_EQ(pass.WriteIndex(), 1U);
}

TEST(RenderFrameModeTest, RasterFallbackEnablesRequestedTemporalAndAoConsumers)
{
    using namespace kpengine::render;
    const RenderFrameModeInput traced{true, true, true, true, true, true, true};
    EXPECT_TRUE(ResolveRenderFrameMode(traced).path_tracing);
    EXPECT_FALSE(ResolveRenderFrameMode(traced).temporal_aa);
    EXPECT_FALSE(ResolveRenderFrameMode(traced).screen_space_ao);
    for (int missing = 0; missing < 5; ++missing)
    {
        auto fallback = traced;
        switch (missing)
        {
        case 0: fallback.path_trace_requested = false; break;
        case 1: fallback.path_trace_available = false; break;
        case 2: fallback.scene_has_tlas = false; break;
        case 3: fallback.scene_has_instances = false; break;
        case 4: fallback.scene_within_capacity = false; break;
        }
        const auto mode = ResolveRenderFrameMode(fallback);
        EXPECT_FALSE(mode.path_tracing);
        EXPECT_TRUE(mode.temporal_aa);
        EXPECT_TRUE(mode.screen_space_ao);
        fallback.temporal_aa_requested = false;
        fallback.screen_space_ao_requested = false;
        EXPECT_FALSE(ResolveRenderFrameMode(fallback).temporal_aa);
        EXPECT_FALSE(ResolveRenderFrameMode(fallback).screen_space_ao);
    }
}

TEST(RenderSystemLifecycleTest, SubmissionFailurePreservesLastSubmittedRasterHistory)
{
    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(fixtures.Info([probe](GraphicsAPIType) {
        return std::make_unique<FakeBackend>(probe);
    })));
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    ASSERT_TRUE(system.EndFrame());
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    const auto rejected_jitter = system.GetMetrics().profile.temporal_aa_jitter_uv;
    probe->fail_submission = true;
    EXPECT_FALSE(system.EndFrame());
    const auto rejected_graph = system.GetMetrics().profile.graph;
    ASSERT_TRUE(rejected_graph);
    EXPECT_FALSE(rejected_graph->frame_succeeded);
    EXPECT_EQ(rejected_graph->failure_stage, "submission");
    ASSERT_TRUE(system.GetMetrics().profile.graph_last_failure);
    EXPECT_EQ(system.GetMetrics().profile.graph_last_failure->cpu_frame, rejected_graph->cpu_frame);
    probe->fail_submission = false;
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    const auto recovered = system.GetMetrics().profile;
    EXPECT_TRUE(recovered.temporal_aa_history_valid);
    EXPECT_FLOAT_EQ(recovered.temporal_aa_jitter_uv.x_, rejected_jitter.x_);
    EXPECT_FLOAT_EQ(recovered.temporal_aa_jitter_uv.y_, rejected_jitter.y_);
    ASSERT_TRUE(system.EndFrame());
    system.Shutdown();
}

TEST(RenderSystemLifecycleTest, ReportsRasterGuideAndAoStorageWhenTaaIsDisabled)
{
    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(fixtures.Info([probe](GraphicsAPIType) {
        return std::make_unique<FakeBackend>(probe);
    })));
    ASSERT_TRUE(system.RequestTemporalAaSettings({false, 0.9f}));
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    auto profile = system.GetMetrics().profile;
    EXPECT_EQ(profile.r7_active_texture_payload_bytes, 320U * 200U * 14U);
    EXPECT_FALSE(profile.r7_active_texture_allocation_bytes.has_value());
    ASSERT_TRUE(system.EndFrame());
    render::ScreenSpaceAoSettings ao;
    ao.enabled = false;
    ASSERT_TRUE(system.RequestScreenSpaceAoSettings(ao));
    ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
    EXPECT_EQ(system.GetMetrics().profile.r7_active_texture_payload_bytes, 320U * 200U * 12U);
    ASSERT_TRUE(system.EndFrame());
    system.Shutdown();
}

TEST(RenderSystemLifecycleTest, RejectedViewportResizeKeepsPresentationAndAllowsRestore)
{
    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(fixtures.Info([probe](GraphicsAPIType) {
        return std::make_unique<FakeBackend>(probe);
    })));
    for (uint32_t width : {640u, 16384u, 16384u, 800u})
    {
        system.RequestSceneRenderTargetExtent(width, width / 2);
        ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
        ASSERT_TRUE(system.EndFrame());
        EXPECT_EQ(system.GetSceneRenderTargetView().width, width == 16384 ? 640u : width);
    }
    system.Shutdown();
}

TEST(RenderSystemLifecycleTest, TaaHistoryRecoversAfterViewportAspectChanges)
{
    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(fixtures.Info([probe](GraphicsAPIType) {
        return std::make_unique<FakeBackend>(probe);
    })));
    for (int frame = 0; frame < 3; ++frame)
    {
        ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
        ASSERT_TRUE(system.EndFrame());
    }
    EXPECT_TRUE(system.GetMetrics().profile.temporal_aa_history_valid);
    probe->render_extent = {800, 400};
    system.RequestSceneRenderTargetExtent(800, 400);
    for (int frame = 0; frame < 3; ++frame)
    {
        probe->events.clear();
        ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
        ASSERT_TRUE(system.EndFrame());
        const auto begin = std::find(probe->events.begin(), probe->events.end(), "begin_frame");
        ASSERT_NE(begin, probe->events.end());
        EXPECT_EQ(std::find(begin, probe->events.end(), "wait_idle"), probe->events.end());
    }
    EXPECT_TRUE(system.GetMetrics().profile.temporal_aa_history_valid);
    system.Shutdown();
}

TEST(RenderSystemLifecycleTest, TaaHistoryResetsOnlyForChangedAoAndShadowSettings)
{
    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(fixtures.Info([probe](GraphicsAPIType) {
        return std::make_unique<FakeBackend>(probe);
    })));
    const auto frame = [&system] {
        EXPECT_TRUE(system.BeginFrame(1.0f / 60.0f));
        EXPECT_TRUE(system.EndFrame());
    };
    frame(); frame(); frame();
    ASSERT_TRUE(system.GetMetrics().profile.temporal_aa_history_valid);
    render::ScreenSpaceAoSettings ao;
    ao.strength = 0.5f;
    ASSERT_TRUE(system.RequestScreenSpaceAoSettings(ao));
    frame();
    EXPECT_FALSE(system.GetMetrics().profile.temporal_aa_history_valid);
    EXPECT_EQ(system.GetMetrics().profile.temporal_aa_reset_reason, "ao_settings_changed");
    frame();
    ASSERT_TRUE(system.GetMetrics().profile.temporal_aa_history_valid);
    const auto resets = system.GetMetrics().profile.temporal_aa_reset_count;
    ASSERT_TRUE(system.RequestScreenSpaceAoSettings(ao));
    frame();
    EXPECT_TRUE(system.GetMetrics().profile.temporal_aa_history_valid);
    EXPECT_EQ(system.GetMetrics().profile.temporal_aa_reset_count, resets);
    render::PathTraceSettings path;
    path.path_tracing_enabled = false;
    path.hybrid_ray_query_shadows_enabled = false;
    ASSERT_TRUE(system.RequestPathTraceSettings(path));
    frame();
    EXPECT_FALSE(system.GetMetrics().profile.temporal_aa_history_valid);
    EXPECT_EQ(system.GetMetrics().profile.temporal_aa_reset_reason, "shadow_mode_changed");
    frame();
    EXPECT_TRUE(system.GetMetrics().profile.temporal_aa_history_valid);
    system.Shutdown();
}

TEST(RenderSystemLifecycleTest, TaaPreparationFailureDoesNotAcquireFrameAndRecovers)
{
    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(fixtures.Info([probe](GraphicsAPIType) {
        return std::make_unique<FakeBackend>(probe);
    })));
    probe->fail_render_target_after = static_cast<int>(probe->targets.size()) + 1;
    probe->events.clear();
    EXPECT_FALSE(system.BeginFrame(1.0f / 60.0f));
    EXPECT_EQ(std::find(probe->events.begin(), probe->events.end(), "begin_frame"),
              probe->events.end());
    probe->fail_render_target_after = -1;
    for (int frame = 0; frame < 3; ++frame)
    {
        ASSERT_TRUE(system.BeginFrame(1.0f / 60.0f));
        ASSERT_TRUE(system.EndFrame());
    }
    EXPECT_TRUE(system.GetMetrics().profile.temporal_aa_history_valid);
    system.Shutdown();
}

TEST(RenderSystemLifecycleTest, HeightFogPrunesZeroDensityAndInvalidatesHistoryOnlyOnVisibleChange)
{
    const auto probe = std::make_shared<BackendProbe>();
    InitFixtures fixtures;
    render::RenderSystem system;
    ASSERT_TRUE(system.Initialize(fixtures.Info([probe](GraphicsAPIType) {
        return std::make_unique<FakeBackend>(probe);
    })));
    const auto frame = [&] {
        EXPECT_TRUE(system.BeginFrame(1.0f / 60.0f));
        EXPECT_TRUE(system.EndFrame());
        return system.GetMetrics().profile;
    };
    frame();
    const auto baseline = frame();
    ASSERT_TRUE(baseline.temporal_aa_history_valid);
    render::HeightFogSettings settings;
    settings.enabled = true;
    settings.density = -1.0f;
    EXPECT_FALSE(system.RequestHeightFogSettings(settings));
    settings.density = 0.0f;
    ASSERT_TRUE(system.RequestHeightFogSettings(settings));
    const auto zero = frame();
    EXPECT_TRUE(zero.height_fog_requested);
    EXPECT_FALSE(zero.height_fog_effective);
    EXPECT_TRUE(zero.temporal_aa_history_valid);
    EXPECT_EQ(zero.r7_active_texture_payload_bytes, baseline.r7_active_texture_payload_bytes);
    EXPECT_TRUE(probe->color_load_overrides.empty());
    probe->begun_targets.clear();
    settings.density = 0.02f;
    ASSERT_TRUE(system.RequestHeightFogSettings(settings));
    const auto enabled = frame();
    EXPECT_TRUE(enabled.height_fog_effective);
    EXPECT_FALSE(enabled.temporal_aa_history_valid);
    EXPECT_EQ(enabled.temporal_aa_reset_reason, "height_fog_changed");
    EXPECT_EQ(enabled.r7_active_texture_payload_bytes, baseline.r7_active_texture_payload_bytes);
    ASSERT_EQ(probe->color_load_overrides.size(), 1u);
    const auto &[target, load] = probe->color_load_overrides.front();
    EXPECT_EQ(load, graphics::RenderTargetLoadOp::Load);
    EXPECT_EQ(std::count(probe->begun_targets.begin(), probe->begun_targets.end(), target), 2);
    ASSERT_TRUE(system.RequestHeightFogSettings(settings));
    EXPECT_TRUE(frame().temporal_aa_history_valid);
    system.Shutdown();
}

TEST(RenderSystemLifecycleTest, PipelineSelectionsKeepContextAndNativeStateIndependent)
{
    const auto left_probe = std::make_shared<BackendProbe>(), right_probe = std::make_shared<BackendProbe>();
    InitFixtures left_fixtures, right_fixtures;
    auto left_info = left_fixtures.Info([left_probe](GraphicsAPIType) { return std::make_unique<FakeBackend>(left_probe); });
    auto right_info = right_fixtures.Info([right_probe](GraphicsAPIType) { return std::make_unique<FakeBackend>(right_probe); });
    right_info.prepared_assets = BuildPreparedCatalog({}, test::LoadPipelineRoot("pipeline/raster.renderpipeline"));
    ASSERT_NE(right_info.prepared_assets, nullptr);
    render::RenderSystem left, right; ASSERT_TRUE(left.Initialize(left_info)); ASSERT_TRUE(right.Initialize(right_info));
    ASSERT_TRUE(left.BeginFrame(1.0f / 60.0f)); ASSERT_TRUE(left.ExecuteEditorCompositePass([] {})); ASSERT_TRUE(left.EndFrame());
    ASSERT_TRUE(right.BeginFrame(1.0f / 60.0f)); ASSERT_TRUE(right.ExecuteEditorCompositePass([] {})); ASSERT_TRUE(right.EndFrame());
    const auto accepted_left = left.GetMetrics().profile.graph;
    const auto accepted_right = right.GetMetrics().profile.graph;
    ASSERT_NE(accepted_left, nullptr); ASSERT_NE(accepted_right, nullptr);
    const auto &left_source = accepted_left->catalog->passes.front();
    const auto &right_source = accepted_right->catalog->passes.front();
    EXPECT_NE(left_source.renderer_context_id, right_source.renderer_context_id);
    EXPECT_TRUE(left_source.selected_root.ends_with("scene3d.renderpipeline"));
    EXPECT_TRUE(right_source.selected_root.ends_with("raster.renderpipeline"));
    EXPECT_NE(left_source.bundle_revision, right_source.bundle_revision);
    right.Shutdown();
    ASSERT_TRUE(left.BeginFrame(1.0f / 60.0f)); ASSERT_TRUE(left.ExecuteEditorCompositePass([] {})); ASSERT_TRUE(left.EndFrame());
    EXPECT_EQ(left.GetMetrics().profile.graph->catalog->passes.front().bundle_revision, left_source.bundle_revision);
    left.Shutdown();
}

class SceneInstanceRecordingTest : public testing::Test
{
protected:
    void SetUp() override
    {
        assets = BuildPreparedCatalog({}, {}, true);
        ASSERT_TRUE(assets);
        resolver = std::make_unique<render::RenderResourceResolver>(backend, *assets);
        materials.SetResourceResolver(resolver.get());
        render::MaterialTemplateDesc description;
        description.shader_program = assets->GetBuiltIn(render::BuiltInRenderAsset::GBufferDebugProgram);
        description.compatible_passes = {render::MaterialPass::GBuffer};
        description.parameters = {{"base_color", Vector4f{1, 1, 1, 1}}};
        const auto type = materials.CreateTemplate(description);
        material = materials.CreateInstance({type, {}});
        ASSERT_EQ(materials.GetInstanceResolution(material).state, render::MaterialResourceState::Ready);
        data::MeshData geometry;
        geometry.vertices.resize(3);
        geometry.indices = {0, 1, 2};
        geometry.sections = {{0, 3, 0}};
        const auto mesh = resolver->GetOrCreateMesh({72, 1, asset::AssetType::KPAT_Mesh}, geometry);
        for (uint32_t i = 0; i < 2; ++i)
        {
            render::SceneDrawItem item;
            item.proxy.handle = {i + 10, 1};
            item.proxy.mesh = mesh; item.proxy.material = material;
            item.proxy.flags.visible = true; item.proxy.flags.selected = i == 1;
            item.proxy.world_transform.position_.x_ = static_cast<float>(i * 2);
            item.pipeline = resolver->FindMaterialPipeline(type, render::MaterialPass::GBuffer);
            item.instanced_pipeline = resolver->FindMaterialPipeline(type, render::MaterialPass::GBufferInstanced);
            item.section_index = 0;
            items.push_back(item);
        }
        ASSERT_TRUE(items.front().instanced_pipeline.IsValid());
        frame.Initialize(backend, 65536);
        Begin(1);
    }
    void Begin(uint64_t number)
    {
        frame.Begin(0, {number, 0, 1.0f / 60.0f}, {320, 200});
        pass = frame.UpdateStableUniform(0x1234, render::PerPassData{});
        std::vector<render::MeshProxy> snapshot;
        for (const auto &item : items) snapshot.push_back(item.proxy);
        recorder.BeginFrame(std::move(snapshot), number);
    }
    std::optional<render::SceneDrawRecordResult> Record()
    { return recorder.TryRecordMeshBatch(items, 0, pass, frame, materials, *resolver, *backend.GetCommandRecorder()); }
    template<typename T> T Read(uint32_t binding, size_t element = 0)
    {
        const auto &desc = probe->binding_descriptions.at(probe->last_bound_set);
        size_t dynamic_index = 0;
        for (const auto &entry : desc.bindings)
            if (const auto *uniform = std::get_if<graphics::UniformBufferBinding>(&entry))
            {
                if (uniform->binding == binding)
                {
                    const auto *data = static_cast<const std::byte *>(backend.MapUniformBuffer(
                        uniform->buffer, frame.GetUniformCapacity()));
                    T result{};
                    std::memcpy(&result, data + uniform->offset + probe->last_dynamic_offsets.at(dynamic_index) + element * sizeof(T), sizeof(T));
                    return result;
                }
                ++dynamic_index;
            }
        ADD_FAILURE() << "missing uniform binding " << binding;
        return {};
    }
    void TearDown() override
    {
        frame.Cleanup(); recorder.Clear();
        materials.SetResourceResolver(nullptr);
        if (resolver) resolver->Cleanup();
    }
    std::shared_ptr<BackendProbe> probe = std::make_shared<BackendProbe>();
    FakeBackend backend{probe};
    std::shared_ptr<const render::PreparedRenderAssetCatalog> assets;
    std::unique_ptr<render::RenderResourceResolver> resolver;
    render::MaterialSystem materials;
    render::MaterialInstanceHandle material;
    std::vector<render::SceneDrawItem> items;
    render::FrameContext frame;
    render::SceneDrawRecorder recorder;
    render::UniformAllocation pass;
};

TEST_F(SceneInstanceRecordingTest, OneDrawPreservesSelectionIdentityAndSubmittedMotionAcrossReordering)
{
    const auto result = Record();
    ASSERT_TRUE(result); ASSERT_TRUE(result->succeeded);
    EXPECT_EQ(result->draw_calls, 1); EXPECT_EQ(result->sections, 2);
    EXPECT_EQ(backend.GetCommandRecorder()->GetProfileCounters().instances_emitted, 2);
    EXPECT_FLOAT_EQ(Read<Vector4f>(9, 0).x_, 0);
    EXPECT_FLOAT_EQ(Read<Vector4f>(9, 1).x_, 1);
    EXPECT_FLOAT_EQ(Read<render::PerObjectData>(1, 0).temporal_identity.x_, 11.0f / 255.0f);
    EXPECT_FLOAT_EQ(Read<render::PerObjectData>(1, 1).temporal_identity.x_, 12.0f / 255.0f);
    EXPECT_FLOAT_EQ(Read<render::PerObjectData>(1).temporal_state.x_, 0);
    const auto first = items[0].proxy.world_transform;
    recorder.CommitSubmittedFrame(true); frame.End();
    items[0].proxy.world_transform.position_.x_ = 9;
    std::swap(items[0], items[1]); Begin(2);
    const auto second = Record(); ASSERT_TRUE(second); ASSERT_TRUE(second->succeeded);
    const auto motion = Read<render::PerObjectData>(1, 1);
    EXPECT_FLOAT_EQ(motion.temporal_state.x_, 1);
    EXPECT_EQ(motion.previous_submitted_model, Matrix4f::MakeTransformMatrix(first).Transpose());
    recorder.CommitSubmittedFrame(false); frame.End();
    items[1].proxy.world_transform.position_.x_ = 15; Begin(3);
    const auto third = Record(); ASSERT_TRUE(third); ASSERT_TRUE(third->succeeded);
    EXPECT_EQ(Read<render::PerObjectData>(1, 1).previous_submitted_model,
              Matrix4f::MakeTransformMatrix(first).Transpose());
}

TEST_F(SceneInstanceRecordingTest, StaticFramesKeepSelectionResetAndGenerationalIdentityFresh)
{
    for (uint64_t number = 1; number <= 3; ++number)
    {
        if (number > 1) Begin(number);
        const auto result = Record(); ASSERT_TRUE(result); ASSERT_TRUE(result->succeeded);
        recorder.CommitSubmittedFrame(true); frame.End();
    }
    items[0].proxy.flags.selected = true;
    items[1].proxy.flags.selected = false;
    Begin(4);
    const auto selected = Record(); ASSERT_TRUE(selected); ASSERT_TRUE(selected->succeeded);
    EXPECT_FLOAT_EQ(Read<Vector4f>(9, 0).x_, 1);
    EXPECT_FLOAT_EQ(Read<Vector4f>(9, 1).x_, 0);
    recorder.CommitSubmittedFrame(true); frame.End();
    recorder.ResetTemporalHistory(); Begin(5);
    const auto reset = Record(); ASSERT_TRUE(reset); ASSERT_TRUE(reset->succeeded);
    EXPECT_FLOAT_EQ(Read<render::PerObjectData>(1).temporal_state.x_, 0);
    recorder.CommitSubmittedFrame(true); frame.End();
    ++items[0].proxy.handle.generation;
    items[0].proxy.world_transform.position_.x_ = 7;
    Begin(6);
    const auto replaced = Record(); ASSERT_TRUE(replaced); ASSERT_TRUE(replaced->succeeded);
    const auto object = Read<render::PerObjectData>(1);
    EXPECT_FLOAT_EQ(object.temporal_state.x_, 0);
    EXPECT_EQ(object.model, Matrix4f::MakeTransformMatrix(items[0].proxy.world_transform).Transpose());
    EXPECT_EQ(object.previous_submitted_model, object.model);
}

TEST_F(SceneInstanceRecordingTest, ShadowRefreshPreservesRecordedScalarMotionAndIdentity)
{
    auto &item = items.front();
    const auto previous = item.proxy.world_transform;
    recorder.CommitSubmittedFrame(true);
    frame.End();
    item.proxy.flags.casts_shadow = true;
    item.proxy.world_transform.position_.x_ = 3.0f;
    Begin(2);

    ASSERT_TRUE(recorder.RecordMeshProxy(item.proxy, pass, frame, materials, *resolver,
        *backend.GetCommandRecorder(), render::MaterialPass::GBuffer, item.section_index).succeeded);
    const auto uploaded = frame.GetProfileCounters().uniform_write_bytes;
    const auto offsets = probe->last_dynamic_offsets;
    ASSERT_TRUE(recorder.RecordShadowCaster(item.proxy, pass, item.pipeline, frame, *resolver,
        *backend.GetCommandRecorder(), item.section_index).succeeded);
    EXPECT_EQ(frame.GetProfileCounters().uniform_write_bytes, uploaded);
    ASSERT_GE(offsets.size(), 2u);
    ASSERT_GE(probe->last_dynamic_offsets.size(), 2u);
    EXPECT_EQ(probe->last_dynamic_offsets[1], offsets[1]);
    const auto object = Read<render::PerObjectData>(1);
    EXPECT_EQ(object.model, Matrix4f::MakeTransformMatrix(item.proxy.world_transform).Transpose());
    EXPECT_EQ(object.previous_submitted_model, Matrix4f::MakeTransformMatrix(previous).Transpose());
    EXPECT_FLOAT_EQ(object.temporal_state.x_, 1.0f);
    EXPECT_FLOAT_EQ(object.temporal_identity.x_, 11.0f / 255.0f);
}

TEST_F(SceneInstanceRecordingTest, BatchAllocationFailureLeavesSpaceForCompleteScalarFallback)
{
    frame.Cleanup(); frame.Initialize(backend, 4096); Begin(2);
    const auto before = frame.GetUniformUsed();
    EXPECT_FALSE(Record().has_value());
    EXPECT_EQ(frame.GetUniformUsed(), before);
    EXPECT_EQ(recorder.GetProfileCounters().instance_allocation_fallbacks, 1);
    for (const auto &item : items)
        EXPECT_TRUE(recorder.RecordMeshProxy(item.proxy, pass, frame, materials, *resolver,
            *backend.GetCommandRecorder(), render::MaterialPass::GBuffer, item.section_index).succeeded);
    EXPECT_EQ(probe->draw_count, 2);
}

TEST_F(SceneInstanceRecordingTest, FragmentedBatchesPreserveCompleteScalarFallbackAcrossFrames)
{
    const auto original = items.front();
    items.clear();
    for (uint32_t i = 0; i < 100; ++i)
    {
        auto item = original;
        item.proxy.handle = {100 + i, 1};
        item.proxy.world_transform.scale_.x_ = (i / 2) % 2 == 0 ? 1.0f : -1.0f;
        items.push_back(item);
    }
    frame.Cleanup(); frame.Initialize(backend, 65536);
    const auto batches = render::SceneDrawListBuilder::BuildBatches(items, true);
    ASSERT_EQ(batches.size(), 50);
    for (uint64_t number = 2; number <= 4; ++number)
    {
        Begin(number);
        const auto reserves = recorder.BuildScalarUniformReserves(items, materials, frame);
        uint64_t sections = 0;
        for (size_t index = 0; index < batches.size(); ++index)
        {
            const auto &batch = batches[index];
            const std::span<const render::SceneDrawItem> group{items.data() + batch.first, batch.count};
            const auto recorded = recorder.TryRecordMeshBatch(group, index, pass, frame, materials,
                *resolver, *backend.GetCommandRecorder(), reserves[batch.first]);
            if (recorded)
            {
                ASSERT_TRUE(recorded->succeeded);
                sections += recorded->sections;
            }
            else for (const auto &item : group)
            {
                const auto scalar = recorder.RecordMeshProxy(item.proxy, pass, frame, materials,
                    *resolver, *backend.GetCommandRecorder(), render::MaterialPass::GBuffer, item.section_index);
                ASSERT_TRUE(scalar.succeeded);
                sections += scalar.sections;
            }
        }
        EXPECT_EQ(sections, 100);
        EXPECT_GT(recorder.GetProfileCounters().instance_batches, 0);
        const size_t alignment = frame.GetUniformAlignment();
        const size_t shadow_stride = (sizeof(render::PerObjectData) + alignment - 1) / alignment * alignment;
        EXPECT_GE(frame.GetUniformCapacity() - frame.GetUniformUsed(), items.size() * shadow_stride);
        recorder.CommitSubmittedFrame(true); frame.End();
    }
}

TEST_F(SceneInstanceRecordingTest, RejectedNativeBindingCannotMasqueradeAsScalarFallback)
{
    probe->fail_resource_binding = true;
    const auto result = Record();
    ASSERT_TRUE(result);
    EXPECT_FALSE(result->succeeded);
    EXPECT_EQ(probe->draw_count, 0);
}

TEST_F(SceneInstanceRecordingTest, AlphaBlendRetainsOrderedPacketsAndCannotOptIntoBatches)
{
    render::MaterialTemplateDesc description;
    description.shader_program = assets->GetBuiltIn(render::BuiltInRenderAsset::GBufferDebugProgram);
    description.compatible_passes = {render::MaterialPass::GBuffer};
    description.pipeline_state.blend_mode = render::MaterialBlendMode::AlphaBlend;
    const auto type = materials.CreateTemplate(description);
    const auto blend = materials.CreateInstance({type, {}});
    EXPECT_FALSE(resolver->FindMaterialPipeline(type, render::MaterialPass::GBufferInstanced).IsValid());
    std::vector<render::MeshProxy> proxies{items[1].proxy, items[0].proxy};
    for (auto &proxy : proxies) proxy.material = blend;
    const auto lists = render::SceneDrawListBuilder::Build(proxies, materials, *resolver, render::MaterialPass::GBuffer);
    EXPECT_TRUE(lists.opaque.empty()); ASSERT_EQ(lists.alpha_blend.size(), 2);
    EXPECT_EQ(lists.alpha_blend[0].proxy.handle, proxies[0].handle);
    EXPECT_EQ(lists.alpha_blend[1].proxy.handle, proxies[1].handle);
}

TEST_F(SceneInstanceRecordingTest, TransparentPassDrawsOnlyBlendedSectionsWithTransientDepth)
{
    using namespace kpengine::render;
    TransparentPass transparent;
    data::PipelineArtifact pipeline;
    EXPECT_FALSE(transparent.PrepareResources(backend, *assets, pipeline));
    const auto program = assets->GetBuiltIn(BuiltInRenderAsset::GBufferDebugProgram);
    pipeline.dependencies.push_back({"transparent", program.Pack(), {}});
    ASSERT_TRUE(transparent.PrepareResources(backend, *assets, pipeline));

    MaterialTemplateDesc description;
    description.shader_program = program;
    description.compatible_passes = {MaterialPass::GBuffer};
    description.pipeline_state.blend_mode = MaterialBlendMode::AlphaBlend;
    const auto white = assets->GetBuiltIn(BuiltInRenderAsset::DefaultWhiteTexture);
    const auto normal = assets->GetBuiltIn(BuiltInRenderAsset::DefaultFlatNormalTexture);
    description.parameters = {{"base_color", Vector4f{1.f, 0.5f, 0.2f, 0.35f}},
                              {"base_color_texture", MaterialTextureSamplerValue{white}, 2u},
                              {"normal_texture", MaterialTextureSamplerValue{normal}, 5u},
                              {"metallic_texture", MaterialTextureSamplerValue{white}, 6u},
                              {"roughness_texture", MaterialTextureSamplerValue{white}, 7u},
                              {"occlusion_texture", MaterialTextureSamplerValue{white}, 8u}};
    const auto blended = materials.CreateInstance({materials.CreateTemplate(description), {}});
    ASSERT_EQ(materials.GetInstanceResolution(blended).state, MaterialResourceState::Ready);

    data::MeshData geometry;
    geometry.vertices.resize(3);
    geometry.indices = {0, 1, 2, 0, 2, 1};
    geometry.sections = {{0, 3, 0}, {3, 3, 1}};
    auto &proxy = items[0].proxy;
    proxy.mesh = resolver->GetOrCreateMesh({73, 1, asset::AssetType::KPAT_Mesh}, geometry);
    proxy.section_materials = {material, blended};
    proxy.world_bounds = {{-0.1f, -0.1f, -0.1f}, {0.1f, 0.1f, 0.1f}};
    items.resize(1);
    recorder.CommitSubmittedFrame(false);
    frame.End();
    Begin(2);

    FullscreenPassResources fullscreen;
    ASSERT_TRUE(fullscreen.Initialize(backend));
    RendererFrameTargets targets;
    targets.Initialize(backend, 320, 200);
    const auto *gbuffer = targets.GetTarget(RenderTargetName::GBuffer);
    ASSERT_NE(gbuffer, nullptr);
    const auto result = transparent.Record(frame, RenderCamera{}, {}, *gbuffer, fullscreen,
                                           recorder, materials, *resolver, *backend.GetCommandRecorder());
    ASSERT_TRUE(result.succeeded);
    ASSERT_EQ(result.draw_calls, 1u);
    EXPECT_EQ(result.sections, 1u);
    EXPECT_FLOAT_EQ(Read<Vector4f>(3).w_, 0.35f);
    const auto &desc = probe->binding_descriptions.at(probe->last_bound_set);
    EXPECT_FALSE(desc.persistent);
    ASSERT_EQ(desc.bindings.size(), 9u);
    for (const unsigned index : {2u, 5u, 6u, 7u, 8u})
    {
        const auto &sampled = std::get<graphics::SampledTextureBinding>(desc.bindings[index]);
        EXPECT_EQ(sampled.binding, index);
        EXPECT_TRUE(sampled.texture.IsValid());
    }
    const auto &depth = std::get<graphics::SampledTextureBinding>(desc.bindings[4]);
    EXPECT_EQ(depth.binding, 4u);
    EXPECT_EQ(depth.texture, gbuffer->GetSampledDepthTexture());
    recorder.CommitSubmittedFrame(true);
    frame.End();
    transparent.Cleanup(backend);
    fullscreen.Cleanup(backend);
    targets.Cleanup();
}

class ParticlePassTest : public testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(assets);
        const auto program = assets->GetBuiltIn(render::BuiltInRenderAsset::GBufferDebugProgram);
        pipeline.dependencies.push_back({"particles", program.Pack(), {}});
        ASSERT_TRUE(fullscreen.Initialize(backend));
        targets.Initialize(backend, 320, 200);
        frame.Initialize(backend, 4096);
        frame.Begin(0, {1}, {320, 200});
    }

    void TearDown() override
    {
        frame.Cleanup();
        particles.Cleanup(backend);
        fullscreen.Cleanup(backend);
        targets.Cleanup();
    }

    render::ParticlePass::Result Record(render::ParticlePass::Packets packets)
    {
        const auto *gbuffer = targets.GetTarget(render::RenderTargetName::GBuffer);
        return particles.Record(frame, render::RenderCamera{}, {}, packets, *gbuffer,
                                fullscreen, *backend.GetCommandRecorder());
    }

    static std::shared_ptr<const render::ParticlePacket> Packet(bool flame = false, float x = 0.f)
    {
        auto packet = std::make_shared<render::ParticlePacket>();
        packet->world_bounds = {{x - 1.f, -1.f, -1.f}, {x + 1.f, 1.f, 1.f}};
        packet->candle_flame = flame;
        packet->samples.push_back({{x, 0.25f, 0.f}, 0.5f, {1.f, 0.3f, 0.1f}, 0.75f});
        return packet;
    }

    std::shared_ptr<BackendProbe> probe = std::make_shared<BackendProbe>();
    FakeBackend backend{probe};
    std::shared_ptr<const render::PreparedRenderAssetCatalog> assets = BuildPreparedCatalog();
    render::ParticlePass particles;
    render::FullscreenPassResources fullscreen;
    render::RendererFrameTargets targets;
    render::FrameContext frame;
    data::PipelineArtifact pipeline;
};

TEST_F(ParticlePassTest, BatchesVisibleEmittersAndRefreshesDepthAfterResize)
{
    ASSERT_TRUE(particles.PrepareResources(backend, *assets, pipeline));
    const std::array packets{Packet(), Packet(false, 200.f), Packet(true)};
    const auto result = Record(packets);
    ASSERT_TRUE(result.succeeded);
    EXPECT_EQ(result.instances, 2u);
    EXPECT_EQ(result.draw_calls, 1u);
    const auto counters = backend.GetCommandRecorder()->GetProfileCounters();
    EXPECT_EQ(counters.draw_calls_emitted, 1u);
    EXPECT_EQ(counters.instances_emitted, 2u);
    EXPECT_EQ(counters.indices_emitted, 12u);
    EXPECT_EQ(probe->storage_create_count, 1);
    const auto &desc = probe->binding_descriptions.at(probe->last_bound_set);
    EXPECT_FALSE(desc.persistent);
    ASSERT_EQ(desc.bindings.size(), 3u);
    const auto storage = std::get<graphics::StorageBufferBinding>(desc.bindings[1]);
    const auto depth = std::get<graphics::SampledTextureBinding>(desc.bindings[2]);
    EXPECT_EQ(depth.texture, targets.GetTarget(render::RenderTargetName::GBuffer)->GetSampledDepthTexture());
    const auto &bytes = probe->storage_payloads.at(storage.buffer);
    std::array<float, 16> packed{};
    ASSERT_EQ(bytes.size(), sizeof(packed));
    std::memcpy(packed.data(), bytes.data(), sizeof(packed));
    EXPECT_EQ(packed, (std::array<float, 16>{0.f, 0.25f, 0.f, 0.5f, 1.f, 0.3f, 0.1f, 0.75f,
                                             0.f, 0.25f, 0.f, -0.5f, 1.f, 0.3f, 0.1f, 0.75f}));

    frame.End();
    targets.RebuildForExtent(backend, 640, 400);
    frame.Begin(0, {2}, {640, 400});
    ASSERT_TRUE(Record(packets).succeeded);
    const auto &next = probe->binding_descriptions.at(probe->last_bound_set);
    EXPECT_EQ(std::get<graphics::StorageBufferBinding>(next.bindings[1]).buffer, storage.buffer);
    const auto next_depth = std::get<graphics::SampledTextureBinding>(next.bindings[2]);
    EXPECT_NE(next_depth.texture, depth.texture);
    EXPECT_EQ(next_depth.texture, targets.GetTarget(render::RenderTargetName::GBuffer)->GetSampledDepthTexture());
}

TEST_F(ParticlePassTest, EmptyOrRejectedPacketsNeverDrawStaleInstances)
{
    ASSERT_TRUE(particles.PrepareResources(backend, *assets, pipeline));
    const std::array visible{Packet()};
    ASSERT_TRUE(Record(visible).succeeded);
    frame.End();
    frame.Begin(0, {2}, {320, 200});
    const std::array hidden{Packet(false, 200.f), std::make_shared<const render::ParticlePacket>()};
    EXPECT_TRUE(Record({}).succeeded);
    EXPECT_TRUE(Record(hidden).succeeded);
    EXPECT_EQ(frame.GetUniformUsed(), 0u);
    probe->fail_storage_write = true;
    EXPECT_FALSE(Record(visible).succeeded);
    probe->fail_storage_write = false;
    probe->fail_resource_binding = true;
    EXPECT_FALSE(Record(visible).succeeded);
    EXPECT_EQ(probe->draw_count, 1);
}

TEST_F(ParticlePassTest, RollsBackFailedMeshAndRetiresResourcesOnce)
{
    const auto meshes = probe->mesh_create_count;
    EXPECT_FALSE(particles.PrepareResources(backend, *assets, {}));
    probe->fail_mesh_creation = true;
    EXPECT_FALSE(particles.PrepareResources(backend, *assets, pipeline));
    EXPECT_EQ(probe->pipeline_destroy_count, 1);
    probe->fail_mesh_creation = false;
    ASSERT_TRUE(particles.PrepareResources(backend, *assets, pipeline));
    ASSERT_TRUE(particles.PrepareResources(backend, *assets, pipeline));
    EXPECT_EQ(probe->mesh_create_count, meshes + 2);
    EXPECT_EQ(probe->pipeline_create_count, 2);
    particles.Cleanup(backend);
    particles.Cleanup(backend);
    EXPECT_EQ(probe->pipeline_destroy_count, 2);
    EXPECT_EQ(probe->mesh_destroy_count, 1);
}

TEST(FrameContextTest, StorageUploadsReuseOnlyAfterFrameSlotRecycleAndCleanUp)
{
    const auto probe = std::make_shared<BackendProbe>();
    FakeBackend backend(probe);
    render::FrameContext frame;
    frame.Initialize(backend, 1024);
    const std::array<uint32_t, 4> values{1, 2, 3, 4};
    EXPECT_FALSE(frame.UploadReadOnlyStorage(std::as_bytes(std::span{values}), 4).buffer.IsValid());
    frame.Begin(0, {1}, {64, 64});
    const auto first = frame.UploadReadOnlyStorage(std::as_bytes(std::span{values}), 4);
    const auto second = frame.UploadReadOnlyStorage(std::as_bytes(std::span{values}), 4);
    ASSERT_TRUE(first.buffer.IsValid());
    EXPECT_NE(first.buffer, second.buffer);
    EXPECT_EQ(probe->storage_create_count, 2);
    EXPECT_EQ(probe->storage_payloads.at(first.buffer).size(), sizeof(values));
    frame.End(); frame.Begin(0, {2}, {64, 64});
    EXPECT_EQ(frame.UploadReadOnlyStorage(std::as_bytes(std::span{values}), 4).buffer, first.buffer);
    EXPECT_EQ(probe->storage_create_count, 2);
    frame.End(); frame.Begin(0, {3}, {64, 64});
    const std::vector<std::byte> larger(8192);
    EXPECT_NE(frame.UploadReadOnlyStorage(larger, 4).buffer, first.buffer);
    EXPECT_EQ(probe->buffer_destroy_count, 1);
    probe->fail_storage_write = true;
    EXPECT_FALSE(frame.UploadReadOnlyStorage(larger, 4).buffer.IsValid());
    frame.Cleanup();
    EXPECT_EQ(probe->buffer_destroy_count, 5);
}

TEST(DeferredLightingPassTest, StorageAllocationFailureFallsBackToSameFullLightSet)
{
    using namespace kpengine::render;
    const auto probe = std::make_shared<BackendProbe>();
    probe->graphics_api = GraphicsAPIType::GRAPHICS_API_VULKAN;
    FakeBackend backend(probe);
    DeferredLightingPass pass;
    const auto assets = BuildPreparedCatalog();
    ASSERT_TRUE(pass.PrepareResources(backend, *assets, false));
    pass.PrepareManyLightsResources(backend, *assets, false);
    FullscreenPassResources fullscreen;
    ASSERT_TRUE(fullscreen.Initialize(backend));
    RendererFrameTargets targets;
    targets.Initialize(backend, 320, 200);
    FrameContext frame;
    frame.Initialize(backend, 4096);
    RenderCamera camera;
    camera.SetFarPlane(80);
    EnvironmentFrameBindings environment;
    std::vector<LightGpuData> lights(64);
    for (auto &light : lights)
    {
        light.enabled = 1;
        light.type = static_cast<uint32_t>(LightGpuType::Point);
        light.position_range = {0, 0, 0, 1000};
    }
    auto &gbuffer = *targets.GetTarget(RenderTargetName::GBuffer);
    DeferredLightingFrameInputs inputs{lights, environment, gbuffer,
        gbuffer.GetColorAttachmentTexture(2), false, {},
        *targets.GetTarget(RenderTargetName::SceneColor),
        *targets.GetTarget(RenderTargetName::DirectionalShadow),
        *targets.GetTarget(RenderTargetName::SpotShadow),
        *targets.GetTarget(RenderTargetName::PointShadow)};
    probe->fail_storage_above_bytes = (kClusterStoragePrefix + 4095) / 4096 * 4096;
    for (const bool throw_failure : {false, true})
    {
        inputs.many_lights = throw_failure ? ManyLightsMode::Sample : ManyLightsMode::Exact;
        probe->throw_storage_create = throw_failure;
        frame.Begin(0, {}, {320, 200});
        const auto result = pass.RecordLighting(frame, camera, inputs, fullscreen, *backend.GetCommandRecorder());
        ASSERT_TRUE(result.succeeded);
        EXPECT_EQ(result.storage_fallback, 1);
        EXPECT_EQ(result.many_lights, ManyLightsMode::Exact);
        EXPECT_EQ(result.many_lights_fallback, throw_failure ? ManyLightsFallback::Storage : ManyLightsFallback::None);
        EXPECT_EQ(result.clustered, 0);
        const auto &bindings = probe->resource_binding_snapshots.back().bindings;
        const auto storage = std::find_if(bindings.begin(), bindings.end(), [](const auto &value) {
            return std::holds_alternative<graphics::StorageBufferBinding>(value);
        });
        ASSERT_NE(storage, bindings.end());
        const auto &bytes = probe->storage_payloads.at(std::get<graphics::StorageBufferBinding>(*storage).buffer);
        ClusterLightingHeader header;
        std::memcpy(&header, bytes.data(), sizeof(header));
        EXPECT_EQ(header.identity[0], kClusterLightingAbi);
        EXPECT_EQ(header.identity[1], lights.size());
        EXPECT_EQ(header.identity[3], 0);
        EXPECT_EQ(std::memcmp(bytes.data() + sizeof(header), lights.data(), lights.size() * sizeof(LightGpuData)), 0);
        frame.End();
    }
    probe->fail_storage_above_bytes = SIZE_MAX;
    probe->throw_storage_create = false;
    for (const size_t count : {8u, 32u, 64u})
    {
        inputs.lights = std::span(lights).first(count);
        frame.Begin(0, {}, {320, 200});
        const auto result = pass.RecordLighting(frame, camera, inputs, fullscreen, *backend.GetCommandRecorder());
        ASSERT_TRUE(result.succeeded);
        EXPECT_EQ(result.many_lights_fallback, ManyLightsFallback::None);
        EXPECT_EQ(result.many_lights, count > 32 ? ManyLightsMode::Sample : ManyLightsMode::Exact);
        frame.End();
    }
    probe->fail_storage_write = true;
    frame.Begin(0, {}, {320, 200});
    EXPECT_FALSE(pass.RecordLighting(frame, camera, inputs, fullscreen, *backend.GetCommandRecorder()).succeeded);
    frame.End();
    frame.Cleanup(); pass.Cleanup(backend); fullscreen.Cleanup(backend); targets.Cleanup();
}

TEST(GeometryDiagnosticTest, SwitchingPipelinesPreservesInstancingAndRestoresLit)
{
    const auto probe = std::make_shared<BackendProbe>();
    FakeBackend backend{probe, true};
    const auto assets = BuildPreparedCatalog({}, {}, true, true);
    ASSERT_TRUE(assets);
    render::RenderResourceResolver resolver{backend, *assets};
    const render::MaterialTemplateHandle type{21, 1};
    render::MaterialTemplateDesc description;
    description.shader_program = assets->GetBuiltIn(render::BuiltInRenderAsset::GBufferDebugProgram);
    description.compatible_passes = {render::MaterialPass::GBuffer};
    ASSERT_EQ(resolver.ResolveTemplate(type, description).state, render::MaterialResourceState::Ready);
    const auto scalar = resolver.FindMaterialPipeline(type, render::MaterialPass::GBuffer);
    const auto instanced = resolver.FindMaterialPipeline(type, render::MaterialPass::GBufferInstanced);
    ASSERT_TRUE(scalar.IsValid());
    ASSERT_TRUE(instanced.IsValid());
    const auto created = probe->pipeline_create_count;
    EXPECT_EQ(resolver.SetGeometryDiagnosticView(render::GeometryDiagnosticView::Triangles),
              render::GeometryDiagnosticView::Triangles);
    EXPECT_NE(resolver.FindMaterialPipeline(type, render::MaterialPass::GBuffer), scalar);
    EXPECT_NE(resolver.FindMaterialPipeline(type, render::MaterialPass::GBufferInstanced), instanced);
    resolver.SetGeometryDiagnosticView(render::GeometryDiagnosticView::Lit);
    EXPECT_EQ(resolver.FindMaterialPipeline(type, render::MaterialPass::GBuffer), scalar);
    EXPECT_EQ(resolver.FindMaterialPipeline(type, render::MaterialPass::GBufferInstanced), instanced);
    EXPECT_EQ(probe->pipeline_create_count, created);
    resolver.ReleaseTemplate(type);
    EXPECT_FALSE(resolver.FindMaterialPipeline(type, render::MaterialPass::GBuffer).IsValid());
    resolver.Cleanup();
}

TEST(GeometryDiagnosticTest, UnsupportedCapabilityFallsBackAndLitRestoresRequestedEffects)
{
    for (const bool supported : {false, true})
    {
        const auto probe = std::make_shared<BackendProbe>();
        InitFixtures fixtures;
        render::RenderSystem system;
        ASSERT_TRUE(system.Initialize(fixtures.Info([probe, supported](GraphicsAPIType) {
            return std::make_unique<FakeBackend>(probe, supported);
        })));
        render::HeightFogSettings fog;
        fog.enabled = true;
        fog.density = 0.02f;
        ASSERT_TRUE(system.RequestHeightFogSettings(fog));
        const auto frame = [&] {
            EXPECT_TRUE(system.BeginFrame(1.0f / 60.0f));
            EXPECT_TRUE(system.EndFrame());
            system.RecordPresentationTime(0.0);
            return system.GetMetrics().profile;
        };
        const auto lit = frame();
        system.SetGeometryDiagnosticView(render::GeometryDiagnosticView::Triangles);
        const auto diagnostic = frame();
        EXPECT_EQ(diagnostic.geometry_diagnostic_view, supported ? 2u : 0u);
        EXPECT_EQ(system.GetGeometryDiagnosticInfo().effective, supported
            ? render::GeometryDiagnosticView::Triangles : render::GeometryDiagnosticView::Lit);
        EXPECT_EQ(system.GetGeometryDiagnosticInfo().triangles_available, supported);
        EXPECT_TRUE(diagnostic.height_fog_requested);
        EXPECT_EQ(diagnostic.height_fog_effective, !supported);
        if (supported)
        {
            EXPECT_FALSE(diagnostic.temporal_aa_effective);
            EXPECT_FALSE(diagnostic.screen_space_ao_effective);
            EXPECT_FALSE(diagnostic.path_tracing_enabled);
        }
        system.SetGeometryDiagnosticView(render::GeometryDiagnosticView::Lit);
        const auto restored = frame();
        EXPECT_EQ(restored.geometry_diagnostic_view, 0u);
        EXPECT_EQ(restored.height_fog_effective, lit.height_fog_effective);
        EXPECT_EQ(restored.temporal_aa_effective, lit.temporal_aa_effective);
        EXPECT_EQ(restored.screen_space_ao_effective, lit.screen_space_ao_effective);
        system.SetGeometryDiagnosticView(render::GeometryDiagnosticView::Clusters);
        EXPECT_EQ(system.GetGeometryDiagnosticInfo().requested, render::GeometryDiagnosticView::Clusters);
        EXPECT_FALSE(system.GetGeometryDiagnosticInfo().clusters_available);
        EXPECT_EQ(frame().geometry_diagnostic_view, 0u);
        system.Shutdown();
    }
}
