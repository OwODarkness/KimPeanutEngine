#include "gi_compose_pass.h"

#include "asset/shader.h"
#include "asset/shader_program.h"
#include "render/frame_context.h"
#include "render/passes/fullscreen_pass_resources.h"
#include "render/prepared_render_asset_catalog.h"

namespace kpengine::render
{
    bool GiComposePass::PrepareResources(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets)
    {
        if (pipeline_.IsValid()) return true;
        const auto program = assets.Get<asset::ShaderProgramResource>(assets.GetBuiltIn(BuiltInRenderAsset::GiComposeProgram));
        if (!program) return false;
        const auto vertex = assets.Get<asset::ShaderResource>(program->GetData(ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL));
        const auto fragment = assets.Get<asset::ShaderResource>(program->GetData(ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL));
        if (!vertex || !fragment || !vertex->data || !fragment->data ||
            vertex->status != asset::ShaderStatus::Ready || fragment->status != asset::ShaderStatus::Ready) return false;
        pipeline_ = backend.CreatePipelineResource(DescribePipeline(*vertex->data, *fragment->data));
        return pipeline_.IsValid();
    }

    graphics::PipelineDesc GiComposePass::DescribePipeline(data::ShaderData &vertex, data::ShaderData &fragment)
    {
        auto desc = FullscreenPassResources::DescribePipeline(vertex, fragment);
        desc.color_attachment_formats = {TextureFormat::TEXTURE_FORMAT_RGBA16F};
        desc.descriptor_binding_descs.resize(1);
        for (uint32_t binding = 0; binding < 5; ++binding)
            desc.descriptor_binding_descs[0].push_back({binding, 1,
                graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER, ShaderStage::SHADER_STAGE_FRAGMENT});
        desc.descriptor_binding_descs[0].push_back({5, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM, ShaderStage::SHADER_STAGE_FRAGMENT});
        return desc;
    }

    void GiComposePass::Cleanup(graphics::RenderBackend &backend)
    {
        if (pipeline_.IsValid()) backend.DestroyPipelineResource(pipeline_);
        pipeline_ = {};
    }

    bool GiComposePass::Record(FrameContext &frame, const RenderTarget &lighting, const RenderTarget &irradiance,
        const RenderTarget &gbuffer, const FullscreenPassResources &fullscreen, graphics::CommandRecorder &recorder,
        Vector4f constant_irradiance, bool write_constant, bool enabled)
    {
        if (!pipeline_.IsValid() || !lighting.IsValid() || !irradiance.IsValid() || !gbuffer.IsValid() ||
            !fullscreen.Mesh().IsValid() || !fullscreen.LinearSampler().IsValid() ||
            (!write_constant && lighting.GetColorAttachmentCount() != 3)) return false;
        const auto constants = frame.AllocateUniform(GiComposeConstants{
            constant_irradiance, {write_constant ? 1.f : 0.f, enabled ? 0.f : 1.f, 0.f, 0.f}});
        if (!constants.IsValid()) return false;
        const auto sampler = fullscreen.LinearSampler();
        const auto bindings = frame.AllocateResourceBindingSet(pipeline_, {0, {
            graphics::SampledTextureBinding{0, 0, lighting.GetColorAttachmentTexture(0), sampler},
            graphics::SampledTextureBinding{0, 1, lighting.GetColorAttachmentTexture(write_constant ? 0 : 2), sampler},
            graphics::SampledTextureBinding{0, 2, irradiance.GetColorAttachmentTexture(0), sampler},
            graphics::SampledTextureBinding{0, 3, gbuffer.GetColorAttachmentTexture(0), sampler},
            graphics::SampledTextureBinding{0, 4, gbuffer.GetColorAttachmentTexture(2), sampler},
            graphics::UniformBufferBinding{0, 5, constants.buffer, constants.offset, constants.range}}});
        if (!bindings.IsValid() || !recorder.BindPipeline(pipeline_)) return false;
        recorder.BindMesh(fullscreen.Mesh());
        if (!recorder.BindResourceBindings(pipeline_, bindings)) return false;
        recorder.DrawIndexed();
        return true;
    }
}
