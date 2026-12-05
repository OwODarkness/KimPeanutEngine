#include "gi_compose_pass.h"

#include "asset/shader.h"
#include "asset/shader_program.h"
#include "render/frame_context.h"
#include "render/passes/fullscreen_pass_resources.h"
#include "render/prepared_render_asset_catalog.h"
#include <cstddef>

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
        graphics::PipelineDesc desc{};
        desc.vert_shader = vertex->data.get();
        desc.frag_shader = fragment->data.get();
        desc.color_attachment_formats = {TextureFormat::TEXTURE_FORMAT_RGBA16F};
        desc.depth_attachment_format = TextureFormat::TEXTURE_FORMAT_UNKNOW;
        desc.binding_descs = {{0, sizeof(data::Vertex), false}};
        desc.attri_descs = {{0, 0, graphics::VertexFormat::VERTEX_FORMAT_TWO_FLOATS, offsetof(data::Vertex, position)},
                           {1, 0, graphics::VertexFormat::VERTEX_FORMAT_TWO_FLOATS, offsetof(data::Vertex, tex_coord)}};
        desc.raster_state.front_face = graphics::FrontFace::FRONT_FACE_COUNTER_CLOCKWISE;
        desc.raster_state.cull_mode = graphics::CullMode::CULL_MODE_BACK;
        desc.descriptor_binding_descs.resize(1);
        for (uint32_t binding = 0; binding < 5; ++binding)
            desc.descriptor_binding_descs[0].push_back({binding, 1,
                graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER, ShaderStage::SHADER_STAGE_FRAGMENT});
        desc.descriptor_binding_descs[0].push_back({5, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM, ShaderStage::SHADER_STAGE_FRAGMENT});
        pipeline_ = backend.CreatePipelineResource(desc);
        return pipeline_.IsValid();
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
        struct alignas(16) Constants { Vector4f irradiance; Vector4f mode; };
        static_assert(sizeof(Constants) == 32);
        const auto constants = frame.AllocateUniform(Constants{constant_irradiance, {write_constant ? 1.f : 0.f, enabled ? 0.f : 1.f, 0.f, 0.f}});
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
