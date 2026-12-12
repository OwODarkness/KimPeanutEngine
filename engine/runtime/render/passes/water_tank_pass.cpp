#include "water_tank_pass.h"

#include <cmath>

#include "asset/shader.h"
#include "asset/shader_program.h"
#include "graphics/backend/common/command_recorder.h"
#include "render/frame_context.h"
#include "render/passes/fullscreen_pass_resources.h"
#include "render/prepared_render_asset_catalog.h"
#include "render/render_camera.h"

namespace kpengine::render
{
    namespace
    {
        using Simulation = physics::WaterTankSimulation;

        struct alignas(16) StepConstants
        {
            Vector4f sim;
            Vector4f motion;
            Vector4f fluid;
        };

        struct alignas(16) SurfaceConstants
        {
            StepConstants step;
            Vector4f viewport;
            Vector4f view_eye;
        };
        static_assert(sizeof(StepConstants) == 48 && sizeof(SurfaceConstants) == 80);

        struct alignas(16) VolumeConstants
        {
            SurfaceConstants surface;
            Matrix4f inverse_view_projection;
            Matrix4f view_projection;
        };
        static_assert(sizeof(VolumeConstants) == 208);

        StepConstants StepData(const physics::WaterStep &step, bool reset)
        {
            return {{static_cast<float>(step.time_seconds), step.dt, reset ? 1.0f : 0.0f, static_cast<float>(Simulation::kGrid)},
                    {0.0f, step.body_y, 0.0f, step.body_velocity_y},
                    {Simulation::kRestDepth, Simulation::kGravity, Simulation::kMaxSpeed, Simulation::kMaxElevation}};
        }

        graphics::PipelineHandle CreatePipeline(graphics::RenderBackend &backend,
            const PreparedRenderAssetCatalog &assets, const data::PipelineArtifact &pipeline,
            std::string_view name, TextureFormat format, bool volume = false)
        {
            const auto program = assets.GetPipelineProgram(pipeline, name);
            if (!program) return {};
            const auto vertex = assets.Get<asset::ShaderResource>(program->GetData(
                ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL));
            const auto fragment = assets.Get<asset::ShaderResource>(program->GetData(
                ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL));
            if (!vertex || !fragment || !vertex->data || !fragment->data ||
                vertex->status != asset::ShaderStatus::Ready || fragment->status != asset::ShaderStatus::Ready)
                return {};
            auto desc = FullscreenPassResources::DescribePipeline(*vertex->data, *fragment->data);
            desc.color_attachment_formats = {format};
            desc.descriptor_binding_descs = {{
                {0, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
                 ShaderStage::SHADER_STAGE_FRAGMENT},
                {1, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM, ShaderStage::SHADER_STAGE_FRAGMENT},
            }};
            if (volume)
            {
                for (uint32_t binding = 2; binding <= 5; ++binding)
                    desc.descriptor_binding_descs[0].push_back({binding, 1,
                        graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER, ShaderStage::SHADER_STAGE_FRAGMENT});
            }
            return backend.CreatePipelineResource(desc);
        }

        template <typename Constants>
        bool Draw(FrameContext &frame, graphics::PipelineHandle pipeline,
                  const RenderTarget &state, const FullscreenPassResources &fullscreen,
                  graphics::CommandRecorder &recorder, const Constants &data, const WaterSceneInputs *scene = nullptr)
        {
            if (!pipeline.IsValid() || !state.IsValid() || !fullscreen.IsReady()) return false;
            const auto uniform = frame.AllocateUniform(data);
            if (!uniform.IsValid()) return false;
            graphics::ResourceBindingSetDesc desc{0, {
                graphics::SampledTextureBinding{0, 0, state.GetColorAttachmentTexture(0), fullscreen.LinearSampler()},
                graphics::UniformBufferBinding{0, 1, uniform.buffer, uniform.offset, uniform.range},
            }};
            if (scene)
            {
                uint32_t binding = 2;
                for (const auto texture : {scene->hdr.GetColorAttachmentTexture(0),
                         scene->gbuffer.GetSampledDepthTexture(), scene->gbuffer.GetColorAttachmentTexture(0),
                         scene->gbuffer.GetColorAttachmentTexture(1)})
                {
                    if (!texture.IsValid()) return false;
                    desc.bindings.emplace_back(graphics::SampledTextureBinding{0, binding++, texture, fullscreen.LinearSampler()});
                }
            }
            const auto bindings = frame.AllocateResourceBindingSet(pipeline, desc);
            if (!bindings.IsValid() || !recorder.BindPipeline(pipeline)) return false;
            recorder.BindMesh(fullscreen.Mesh());
            if (!recorder.BindResourceBindings(pipeline, bindings)) return false;
            recorder.DrawIndexed();
            return !recorder.HasRecordingFailure();
        }
    }

    graphics::RenderTargetDesc WaterTankPass::DescribeState()
    {
        graphics::RenderTargetDesc desc{Simulation::kGrid, Simulation::kGrid};
        desc.color_attachments = {{TextureFormat::TEXTURE_FORMAT_RGBA16F,
            graphics::RenderTargetLoadOp::Clear, graphics::RenderTargetStoreOp::Store, {0, 0, 0, 0}}};
        return desc;
    }

    bool WaterTankPass::PrepareResources(graphics::RenderBackend &backend,
                                         const PreparedRenderAssetCatalog &assets,
                                         const data::PipelineArtifact &pipeline, bool volume)
    {
        if (step_.IsValid() && surface_.IsValid()) return volume_ == volume;
        volume_ = volume;
        step_ = CreatePipeline(backend, assets, pipeline, "water_step", TextureFormat::TEXTURE_FORMAT_RGBA16F);
        if (!step_.IsValid()) return false;
        surface_ = CreatePipeline(backend, assets, pipeline, "water_surface", TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB, volume);
        if (!surface_.IsValid())
        {
            Cleanup(backend);
            return false;
        }
        const auto desc = DescribeState();
        for (auto *target : {&history_, &scratch_, &output_})
        {
            *target = std::make_unique<RenderTarget>();
            (*target)->Initialize(backend, desc);
            if (!(*target)->IsValid())
            {
                Cleanup(backend);
                return false;
            }
        }
        return true;
    }

    void WaterTankPass::Cleanup(graphics::RenderBackend &backend)
    {
        if (step_.IsValid()) backend.DestroyPipelineResource(step_);
        if (surface_.IsValid()) backend.DestroyPipelineResource(surface_);
        for (auto *target : {&history_, &scratch_, &output_})
            if (*target) (*target)->Cleanup();
        *this = {};
    }

    bool WaterTankPass::RecordStep(FrameContext &frame, const RenderTarget &state,
        const FullscreenPassResources &fullscreen, graphics::CommandRecorder &recorder, bool second, uint32_t freeze_frame)
    {
        if (stage_ != (second ? Stage::Predicted : Stage::Idle) ||
            &state != (second ? Scratch() : History())) return false;
        if (!second)
            pending_ = simulation_.PlanFrame(frame.GetGlobals().delta_seconds, freeze_frame);
        if (!Draw(frame, step_, state, fullscreen, recorder,
                  StepData(pending_.steps[second ? 1 : 0], !second && !history_valid_))) return false;
        stage_ = second ? Stage::Integrated : Stage::Predicted;
        return true;
    }

    bool WaterTankPass::RecordSurface(FrameContext &frame, const RenderTarget &state,
        const FullscreenPassResources &fullscreen, graphics::CommandRecorder &recorder,
        const RenderTarget &target, const RenderCamera &camera, const WaterSceneInputs *scene)
    {
        if (stage_ != Stage::Integrated || &state != Output() || !target.IsValid() || volume_ != (scene != nullptr) ||
            target.GetColorAttachmentCount() != 1 ||
            target.GetDescription().color_attachments[0].format != TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB)
            return false;
        const auto &rotation = camera.GetRotation();
        const float scale = std::abs(camera.GetCameraData().proj[1][1]);
        if (!std::isfinite(scale) || scale <= 0.0f) return false;
        const SurfaceConstants data{
            StepData(pending_.steps.back(), false),
            {static_cast<float>(target.GetWidth()), static_cast<float>(target.GetHeight()),
             math::DegreeToRadian(rotation.yaw_), math::DegreeToRadian(rotation.pitch_)},
            {camera.GetPosition(), (camera.GetProjectionMode() == CameraProjectionMode::Orthographic ? -1.0f : 1.0f) / scale}};
        if (scene)
        {
            const auto vp = camera.GetViewProjectionMatrix();
            const VolumeConstants constants{data, vp.Inverse().Transpose(), vp.Transpose()};
            if (!Draw(frame, surface_, state, fullscreen, recorder, constants, scene)) return false;
        }
        else if (!Draw(frame, surface_, state, fullscreen, recorder, data)) return false;
        stage_ = Stage::Presented;
        return true;
    }

    void WaterTankPass::CommitSubmittedFrame(bool submitted) noexcept
    {
        if (submitted && stage_ == Stage::Presented)
        {
            history_.swap(output_);
            simulation_.Commit(pending_);
            history_valid_ = true;
        }
        stage_ = Stage::Idle;
    }
}
