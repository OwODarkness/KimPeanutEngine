#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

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
#include "render/shader_lab/shader_unit_cases.h"
#include "resource/resource_pipeline.h"
#include "window/window_system.h"

namespace
{
    using namespace kpengine;

    class ShaderLabGpuTest : public testing::TestWithParam<GraphicsAPIType>
    {
    protected:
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
                if (target_.IsValid())
                    backend_->DestroyRenderTarget(target_);
                backend_->Cleanup();
                if (const auto diagnostic = backend_->GetValidationDiagnostic())
                    ADD_FAILURE() << *diagnostic;
            }
            if (window_)
                window_->Cleanup();
        }

        void RunCase(std::string_view case_id, const char *filename, uint32_t steps)
        {
            ASSERT_EQ(render::ShaderUnitCases::StepCount(case_id), steps);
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
            ASSERT_TRUE(cases_.Prepare(*backend_, *vertex->data, *fragment->data, case_id, error)) << error;

            results_.resize(steps);
            std::vector<uint64_t> submissions;
            for (uint32_t step = 0; step < steps; ++step)
            {
                SCOPED_TRACE(step);
                window_->PollEvents();
                const auto before = backend_->GetLastSubmittedSerial();
                backend_->BeginFrame();
                RecordStep(step);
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
                const auto report = cases_.Evaluate(step, image.native_pixels);
                EXPECT_TRUE(report.at("passed").get<bool>()) << report.dump();
            }

            // A lit frame must fail the disabled-light oracle. Full GI confidence
            // must likewise fail the zero-confidence preservation check.
            const auto wrong_step = cases_.Evaluate(0, results_.back()->image.native_pixels);
            EXPECT_FALSE(wrong_step.at("passed").get<bool>()) << wrong_step.dump();
        }

    private:
        void RecordStep(uint32_t step)
        {
            auto *recorder = backend_->GetCommandRecorder();
            ASSERT_NE(recorder, nullptr);
            const auto index = backend_->GetCurrentFrameIndex();
            ASSERT_LT(index, frames_.size());
            auto &frame = frames_[index];
            frame.Begin(index, {step + 1}, {kExtent, kExtent});
            std::string error;
            const bool started = recorder->BeginRenderTarget(target_);
            const bool recorded = started && cases_.Record(frame, *recorder, step, error);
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

        static constexpr uint32_t kExtent = render::ShaderUnitCases::kExtent;
        std::unique_ptr<WindowSystem> window_;
        std::unique_ptr<graphics::RenderBackend> backend_;
        bool initialized_ = false;
        bool drained_ = false;
        render::ShaderUnitCases cases_;
        graphics::RenderTargetHandle target_;
        std::vector<render::FrameContext> frames_;
        std::vector<std::optional<graphics::RenderTargetReadbackResult>> results_;
    };

    TEST_P(ShaderLabGpuTest, DirectionalNormalIncidence)
    {
        RunCase("lighting.directional.normal_incidence", "deferred_lighting.shader", 4);
    }

    TEST_P(ShaderLabGpuTest, GiComposeConfidence)
    {
        RunCase("gi.compose.confidence", "gi_compose.shader", 3);
    }

    INSTANTIATE_TEST_SUITE_P(Native, ShaderLabGpuTest,
        testing::Values(GraphicsAPIType::GRAPHICS_API_VULKAN, GraphicsAPIType::GRAPHICS_API_OPENGL),
        [](const testing::TestParamInfo<GraphicsAPIType> &param)
        {
            return param.param == GraphicsAPIType::GRAPHICS_API_VULKAN ? "Vulkan" : "OpenGL";
        });
}
