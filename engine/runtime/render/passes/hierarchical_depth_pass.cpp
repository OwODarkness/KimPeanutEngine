#include "hierarchical_depth_pass.h"
#include "asset/shader.h"
#include "asset/shader_program.h"
#include "render/frame_context.h"
#include "render/gi/hierarchical_depth.h"
#include "render/render_camera.h"
#include "render/passes/fullscreen_pass_resources.h"
#include "render/prepared_render_asset_catalog.h"

namespace kpengine::render
{
    bool HierarchicalDepthPass::PrepareResources(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets)
    {
        if (!backend.GetCapabilities().rg32f_render_targets) return false;
        if (!sampler_.IsValid())
        {
            graphics::SamplerSettings settings{};
            settings.min_filter = settings.mag_filter = graphics::SamplerFilterType::SAMPLER_FILTER_NEAREST;
            settings.mipmap_mode = graphics::SamplerMipmapMode::SAMPLER_MIPMAP_MODE_NEAREST;
            settings.enable_anisotropy = false;
            sampler_ = backend.CreateSampler(settings);
        }
        if (!sampler_.IsValid()) return false;
        if (pipeline_.IsValid()) return true;
        const auto program = assets.Get<asset::ShaderProgramResource>(assets.GetBuiltIn(BuiltInRenderAsset::HierarchicalDepthProgram));
        if (!program) return false;
        const auto vertex = assets.Get<asset::ShaderResource>(program->GetData(ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL));
        const auto fragment = assets.Get<asset::ShaderResource>(program->GetData(ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL));
        if (!vertex || !fragment || !vertex->data || !fragment->data ||
            vertex->status != asset::ShaderStatus::Ready || fragment->status != asset::ShaderStatus::Ready) return false;
        auto desc = FullscreenPassResources::DescribePipeline(*vertex->data, *fragment->data);
        desc.color_attachment_formats = {TextureFormat::TEXTURE_FORMAT_RG32F};
        desc.descriptor_binding_descs = {{{0, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER, ShaderStage::SHADER_STAGE_FRAGMENT},
                                        {1, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM, ShaderStage::SHADER_STAGE_FRAGMENT}}};
        pipeline_ = backend.CreatePipelineResource(desc);
        return pipeline_.IsValid();
    }

    void HierarchicalDepthPass::Cleanup(graphics::RenderBackend &backend)
    {
        if (pipeline_.IsValid()) backend.DestroyPipelineResource(pipeline_);
        pipeline_ = {};
        if (sampler_.IsValid()) backend.DestroySampler(sampler_);
        sampler_ = {};
    }

    bool HierarchicalDepthPass::Record(FrameContext &frame, const RenderCamera &camera, const RenderTarget &source,
        const RenderTarget &output, const FullscreenPassResources &fullscreen, graphics::CommandRecorder &recorder, bool initialize)
    {
        if (!pipeline_.IsValid() || !source.IsValid() || !output.IsValid() || !fullscreen.IsReady() ||
            !HierarchicalDepth::SupportedExtent(source.GetWidth(), source.GetHeight())) return false;
        const uint32_t expected_width = initialize ? source.GetWidth() : (source.GetWidth() + 1) / 2;
        const uint32_t expected_height = initialize ? source.GetHeight() : (source.GetHeight() + 1) / 2;
        if (output.GetWidth() != expected_width || output.GetHeight() != expected_height) return false;
        struct alignas(16) Constants { Matrix4f inverse_projection; Vector4f mode; };
        const auto constants = frame.AllocateUniform(Constants{camera.GetCameraData().proj.Inverse(),
            {initialize ? 1.f : 0.f, 0.f, 0.f, 0.f}});
        if (!constants.IsValid()) return false;
        const auto texture = initialize ? source.GetSampledDepthTexture() : source.GetColorAttachmentTexture(0);
        const auto bindings = frame.AllocateResourceBindingSet(pipeline_, {0, {
            graphics::SampledTextureBinding{0, 0, texture, sampler_},
            graphics::UniformBufferBinding{0, 1, constants.buffer, constants.offset, constants.range}}});
        if (!bindings.IsValid() || !recorder.BindPipeline(pipeline_)) return false;
        recorder.BindMesh(fullscreen.Mesh());
        if (!recorder.BindResourceBindings(pipeline_, bindings)) return false;
        recorder.DrawIndexed();
        return true;
    }
}
