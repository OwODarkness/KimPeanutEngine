#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "asset/asset_manager.h"
#include "asset/shader_program.h"
#include "config/path.h"
#include "render/frame_context.h"
#include "render/light/clustered_lighting.h"
#include "render/shader_lab/shader_lab_metrics.h"
#include "render/shader_lab/shader_unit_cases.h"
#include "resource/resource_pipeline.h"
#include "window/window_system.h"

namespace
{
    using namespace kpengine;

    class ShaderLabGpuTest : public testing::TestWithParam<GraphicsAPIType>
    {
    protected:
        struct Draw
        {
            render::ShaderUnitCases &program;
            uint32_t step;
            const render::ClusteredLighting *clusters = nullptr;
        };

        void SetUp() override
        {
            constexpr auto variable = "KPENGINE_RUN_SHADER_LAB_GPU_TESTS";
#if defined(_MSC_VER)
            char value[2]{};
            size_t length = 0;
            const bool enabled = getenv_s(&length, value, sizeof(value), variable) == 0 && value[0] == '1';
#else
            const char *value = std::getenv(variable);
            const bool enabled = value && std::string_view(value) == "1";
#endif
            if (!enabled)
                GTEST_SKIP() << "Set KPENGINE_RUN_SHADER_LAB_GPU_TESTS=1 on a GPU desktop";

            backend_ = graphics::RenderBackend::CreateGraphicsBackEnd(GetParam());
            if (!backend_)
                GTEST_SKIP() << "Selected graphics backend was not built";

            window_ = WindowSystem::CreateWindowSystem(WindowAPIType::WINDOW_API_GLFW);
            ASSERT_NE(window_, nullptr);
            ASSERT_TRUE(window_->Initialize({320, 180, "Shader Lab unit test", GetParam(), false}));
            backend_->BindWindowResize(window_->resize_event_dispatcher_);
            backend_->Initialize(window_->GetNativeHandle());
            initialized_ = true;
            ASSERT_NE(backend_->GetRenderTargetReadback(), nullptr);

            graphics::RenderTargetDesc desc{};
            desc.width = desc.height = kExtent;
            desc.color_attachments = {{TextureFormat::TEXTURE_FORMAT_RGBA16F}};
            target_ = backend_->CreateRenderTarget(desc);
            ASSERT_TRUE(target_.IsValid());
            frames_.resize(backend_->GetFramesInFlight());
            for (auto &frame : frames_)
                frame.Initialize(*backend_, 64 * 1024);
        }

        void TearDown() override
        {
            if (initialized_)
            {
                if (!drained_)
                    backend_->WaitIdle();
                for (auto &frame : frames_)
                    frame.Cleanup();
                cases_.Cleanup(*backend_);
                sampled_.Cleanup(*backend_);
                if (target_.IsValid())
                    backend_->DestroyRenderTarget(target_);
                backend_->Cleanup();
                if (const auto diagnostic = backend_->GetValidationDiagnostic())
                    ADD_FAILURE() << *diagnostic;
            }
            if (window_)
                window_->Cleanup();
        }

        void PrepareCase(render::ShaderUnitCases &unit, std::string_view case_id, const char *filename)
        {
            auto &assets = asset::AssetManager::GetInstance();
            const auto id = assets.LoadSync(GetShaderDirectory() + filename);
            ASSERT_TRUE(id.IsValid()) << filename;
            const auto program = assets.GetResource<asset::ShaderProgramResource>(id);
            ASSERT_TRUE(program);
            resource::ResourcePipeline pipeline;
            pipeline.Initialize({GetParam()});
            pipeline.ProcessShader(program->GatherShaders(asset::ShaderProgramVariant::Bound));
            const auto vertex = program->GetShader(ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL);
            const auto fragment = program->GetShader(ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL);
            ASSERT_TRUE(vertex && vertex->data && vertex->status == asset::ShaderStatus::Ready);
            ASSERT_TRUE(fragment && fragment->data && fragment->status == asset::ShaderStatus::Ready);
            ASSERT_EQ(vertex->data->api, GetParam());
            ASSERT_EQ(fragment->data->api, GetParam());
            std::string error;
            ASSERT_TRUE(unit.Prepare(*backend_, *vertex->data, *fragment->data, case_id, error)) << error;
        }

        void RunDraws(const std::vector<Draw> &draws)
        {
            const auto steps = static_cast<uint32_t>(draws.size());
            results_.resize(steps);
            std::vector<uint64_t> submissions;
            for (uint32_t step = 0; step < steps; ++step)
            {
                SCOPED_TRACE(step);
                window_->PollEvents();
                const auto before = backend_->GetLastSubmittedSerial();
                backend_->BeginFrame();
                RecordStep(step, draws[step]);
                backend_->EndFrame();
                if (HasFatalFailure())
                    return;
                submissions.push_back(backend_->GetLastSubmittedSerial());
                ASSERT_GT(submissions.back(), before);
            }

            // Flush the final outstanding readbacks once, outside the draw loop.
            backend_->WaitIdle();
            drained_ = true;
            for (uint32_t step = 0; step < steps; ++step)
            {
                SCOPED_TRACE(step);
                ASSERT_TRUE(results_[step].has_value());
                const auto &result = *results_[step];
                ASSERT_TRUE(result.IsSuccess()) << result.diagnostic;
                const auto &image = result.image;
                ASSERT_EQ(image.plane, graphics::ReadbackPlane::Rgba16F);
                ASSERT_EQ(image.frame_number, step + 1);
                ASSERT_EQ(image.submission_serial, submissions[step]);
                ASSERT_EQ(image.width, kExtent);
                ASSERT_EQ(image.height, kExtent);
            }
        }

        void RunCase(std::string_view case_id, const char *filename, uint32_t steps)
        {
            ASSERT_EQ(render::ShaderUnitCases::StepCount(case_id), steps);
            ASSERT_NO_FATAL_FAILURE(PrepareCase(cases_, case_id, filename));
            std::vector<Draw> draws;
            for (uint32_t step = 0; step < steps; ++step)
                draws.push_back({cases_, step});
            ASSERT_NO_FATAL_FAILURE(RunDraws(draws));
            for (uint32_t step = 0; step < steps; ++step)
            {
                SCOPED_TRACE(step);
                const auto &image = results_[step]->image;
                const auto report = cases_.Evaluate(step, image.native_pixels);
                EXPECT_TRUE(report.at("passed").get<bool>()) << report.dump();
            }

            // A lit frame must fail the disabled-light oracle. Full GI confidence
            // must likewise fail the zero-confidence preservation check.
            const auto wrong_step = cases_.Evaluate(0, results_.back()->image.native_pixels);
            EXPECT_FALSE(wrong_step.at("passed").get<bool>()) << wrong_step.dump();
        }

        static constexpr uint32_t kExtent = render::ShaderUnitCases::kExtent;
        render::ShaderUnitCases cases_;
        render::ShaderUnitCases sampled_;
        std::vector<std::optional<graphics::RenderTargetReadbackResult>> results_;

    private:
        void RecordStep(uint32_t step, const Draw &draw)
        {
            auto *recorder = backend_->GetCommandRecorder();
            ASSERT_NE(recorder, nullptr);
            const auto index = backend_->GetCurrentFrameIndex();
            ASSERT_LT(index, frames_.size());
            auto &frame = frames_[index];
            frame.Begin(index, {step + 1}, {kExtent, kExtent});
            std::string error;
            const bool started = recorder->BeginRenderTarget(target_);
            const bool recorded = started && (draw.clusters
                ? draw.program.RecordClustered(frame, *recorder, *draw.clusters, draw.step, error)
                : draw.program.Record(frame, *recorder, draw.step, error));
            if (started)
                recorder->EndRenderTarget();
            frame.End();
            ASSERT_TRUE(recorded) << error;
            ASSERT_FALSE(recorder->HasRecordingFailure());
            ASSERT_TRUE(recorder->HasProfileCounters());
            ASSERT_EQ(recorder->GetProfileCounters().draw_calls_emitted, 1u);
            ASSERT_TRUE(backend_->GetRenderTargetReadback()->EnqueueRenderTargetReadback(
                {target_, step + 1, graphics::ReadbackPlane::Rgba16F},
                [this, step](graphics::RenderTargetReadbackResult result)
                {
                    EXPECT_FALSE(results_[step].has_value());
                    results_[step] = std::move(result);
                }));
        }

        std::unique_ptr<WindowSystem> window_;
        std::unique_ptr<graphics::RenderBackend> backend_;
        bool initialized_ = false;
        bool drained_ = false;
        graphics::RenderTargetHandle target_;
        std::vector<render::FrameContext> frames_;
    };

    TEST_P(ShaderLabGpuTest, DirectionalNormalIncidence)
    {
        RunCase("lighting.directional.normal_incidence", "deferred_lighting.shader", 4);
    }

    TEST_P(ShaderLabGpuTest, GiComposeConfidence)
    {
        RunCase("gi.compose.confidence", "gi_compose.shader", 3);
    }

    TEST_P(ShaderLabGpuTest, ManyLightsDenseHdr)
    {
        using namespace kpengine::render;
        constexpr auto fixture = "lighting.directional.normal_incidence";
        ASSERT_NO_FATAL_FAILURE(PrepareCase(cases_, fixture, "deferred_lighting.shader"));
        ASSERT_NO_FATAL_FAILURE(PrepareCase(sampled_, fixture, "many_lights.shader"));

        // The fixture reconstructs the plane z=0 with an identity inverse view-projection.
        ClusterLightingView view{Matrix4f::Identity(), Matrix4f::Identity(), kExtent, kExtent, .1f, 2, true};
        view.view[2][3] = -1;
        view.projection[2][3] = 1;
        std::vector<LightGpuData> lights(1000);
        for (size_t i = 0; i < lights.size(); ++i)
        {
            auto &light = lights[i];
            const bool spot = i % 2 != 0;
            light.enabled = 1;
            light.type = static_cast<uint32_t>(spot ? LightGpuType::Spot : LightGpuType::Point);
            light.position_range = {spot ? .4f : -.4f, .12f * static_cast<float>(i % 7) - .36f, .75f, 2};
            light.direction_inner_cone = {0, 0, -1, .4f};
            light.outer_cone_radians = .95f;
            light.color_intensity = spot ? Vector4f{.3f, .8f, 1, .03f} : Vector4f{1, .6f, .2f, .02f};
        }
        lights[0].color_intensity.w_ = 2;
        ClusteredLighting exact, dense, overflow, misses, disabled;
        ClusterLightingSettings settings;
        settings.depth_slices = 1;
        settings.max_lights_per_cluster = 1024;
        ASSERT_EQ(exact.Prepare(lights, view, settings).header.identity[0], kClusterLightingAbi);
        settings.many_lights = true;
        ASSERT_EQ(dense.Prepare(lights, view, settings).header.identity[0], kManyLightsAbi);
        settings.max_lights_per_cluster = 128;
        ASSERT_EQ(overflow.Prepare(lights, view, settings).dense_overflowed_clusters, 1u);
        for (auto &light : lights) light.enabled = 0;
        disabled.Prepare(lights, view, settings);
        for (auto &light : lights)
        {
            light.enabled = 1;
            if (light.type == static_cast<uint32_t>(LightGpuType::Point))
                light.position_range.w_ = .25f;
            else
                light.direction_inner_cone.z_ = 1;
        }
        ASSERT_EQ(misses.Prepare(lights, view, settings).dense_overflowed_clusters, 1u);

        // Both emitters start outside the prefix in distinct lanes. The other 998
        // points stay enabled to exercise promotion and preserve the dense domain.
        LightGpuData point{};
        point.enabled = 1;
        point.type = static_cast<uint32_t>(LightGpuType::Point);
        point.position_range = {0, 0, .75f, 2};
        lights.assign(lights.size(), point);
        lights[256].color_intensity = {1, 0, 0, 4};
        lights[997].color_intensity = {0, 1, 0, 2};
        ClusteredLighting pair_exact, pair_dense;
        settings.max_lights_per_cluster = 1024;
        settings.many_lights = false;
        pair_exact.Prepare(lights, view, settings);
        settings.many_lights = true;
        const auto &pair = pair_dense.Prepare(lights, view, settings);
        ASSERT_EQ(pair.header.identity[0], kManyLightsAbi);
        ASSERT_EQ(pair.dense_overflowed_clusters, 0u);

        constexpr uint32_t phases = 256;
        std::vector<Draw> draws{{cases_, 0, &exact}, {sampled_, 0, &exact},
                                {sampled_, 0, &misses}, {sampled_, 0, &disabled}};
        const auto sample_window = [&](const ClusteredLighting &clusters) {
            const auto first = draws.size();
            for (uint32_t phase = 0; phase < phases; ++phase)
                draws.push_back({sampled_, phase, &clusters});
            draws.push_back({sampled_, 0, &clusters});
            return first;
        };
        const auto cell_first = sample_window(dense);
        const auto slice_first = sample_window(overflow);
        const auto pair_reference = draws.size();
        draws.push_back({cases_, 0, &pair_exact});
        for (uint32_t phase = 0; phase < 8; ++phase)
            draws.push_back({sampled_, phase, &pair_dense});
        ASSERT_NO_FATAL_FAILURE(RunDraws(draws));

        const auto pixels = [&](size_t i) -> const auto & { return results_[i]->image.native_pixels; };
        EXPECT_EQ(pixels(0), pixels(1)) << "v2 must force the exact path";
        for (size_t i : {2u, 3u})
        {
            const auto dark = MeasureShaderLabGi(pixels(i), kExtent, kExtent, {0, 0, kExtent, kExtent}, false);
            ASSERT_FALSE(dark.is_null());
            EXPECT_EQ(dark.at("max").get<double>(), 0.0);
        }

        const auto mean = [&](size_t frame, const std::array<uint32_t, 4> &region) {
            const auto stats = MeasureShaderLabGi(pixels(frame), kExtent, kExtent, region, false);
            EXPECT_FALSE(stats.is_null()) << "invalid, negative or nonfinite linear RGB at frame " << frame;
            return stats.is_null() ? 0.0 : stats.at("mean").get<double>();
        };
        for (const auto first : {cell_first, slice_first})
        {
            SCOPED_TRACE(first == cell_first ? "dense cell" : "overflow slice");
            EXPECT_EQ(pixels(first), pixels(first + phases)) << "same phase must replay exactly";
            EXPECT_NE(pixels(first), pixels(first + 1)) << "sampling never varied";
            // Keep point and spot errors from cancelling across the image.
            for (uint32_t x = 0; x < kExtent; x += 3)
            {
                SCOPED_TRACE(x);
                const std::array<uint32_t, 4> region{x, 0, 3, kExtent};
                const double reference = mean(0, region);
                ASSERT_GT(reference, 0);
                double sum = 0;
                for (size_t i = 0; i < phases; ++i)
                    sum += mean(first + i, region);
                EXPECT_NEAR(sum / phases, reference, .02 * reference);
            }
        }

        // A missed second emitter must fail even if a rare large weight restores the mean.
        for (uint32_t y = 0; y < kExtent; ++y)
        for (uint32_t x = 0; x < kExtent; ++x)
        {
            const std::array<uint32_t, 4> pixel{x, y, 1, 1};
            const double reference = mean(pair_reference, pixel);
            ASSERT_GT(reference, 0);
            for (size_t i = pair_reference + 1; i < draws.size(); ++i)
                ASSERT_NEAR(mean(i, pixel), reference, .002 * reference)
                    << "phase " << (i - pair_reference - 1) << ", pixel (" << x << ", " << y << ')';
        }
    }

    INSTANTIATE_TEST_SUITE_P(Native, ShaderLabGpuTest,
        testing::Values(GraphicsAPIType::GRAPHICS_API_VULKAN, GraphicsAPIType::GRAPHICS_API_OPENGL),
        [](const testing::TestParamInfo<GraphicsAPIType> &param)
        {
            return param.param == GraphicsAPIType::GRAPHICS_API_VULKAN ? "Vulkan" : "OpenGL";
        });
}
