#include "particle_pass.h"

#include <cstddef>

#include "asset/shader.h"
#include "asset/shader_program.h"
#include "data/mesh.h"
#include "graphics/backend/common/command_recorder.h"
#include "render/frame_context.h"
#include "render/particle_source.h"
#include "render/passes/fullscreen_pass_resources.h"
#include "render/prepared_render_asset_catalog.h"
#include "render/render_camera.h"
#include "render/render_target.h"
#include "render/render_world/frustum.h"
#include "render/temporal_jitter.h"

namespace kpengine::render
{
    bool ParticlePass::PrepareResources(graphics::RenderBackend &backend,
                                        const PreparedRenderAssetCatalog &assets,
                                        const data::PipelineArtifact &pipeline)
    {
        if (pipeline_.IsValid() && quad_.IsValid()) return true;
        const auto program = assets.GetPipelineProgram(pipeline, "particles");
        if (!program) return false;
        const auto vertex = assets.Get<asset::ShaderResource>(program->GetData(
            ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL));
        const auto fragment = assets.Get<asset::ShaderResource>(program->GetData(
            ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL));
        if (!vertex || !fragment || !vertex->data || !fragment->data ||
            vertex->status != asset::ShaderStatus::Ready || fragment->status != asset::ShaderStatus::Ready)
            return false;

        return PrepareResources(backend, *vertex->data, *fragment->data);
    }

    bool ParticlePass::PrepareResources(graphics::RenderBackend &backend, data::ShaderData &vertex,
                                        data::ShaderData &fragment)
    {
        static_assert(sizeof(Instance) == 32 && offsetof(Instance, center_size) == 0 &&
                      offsetof(Instance, color_opacity) == 16);
        if (pipeline_.IsValid() && quad_.IsValid()) return true;
        if (backend.GetCapabilities().max_readonly_storage_buffer_bytes < kMaxParticleInstances * sizeof(Instance))
            return false;
        graphics::PipelineDesc desc{};
        desc.vert_shader = &vertex;
        desc.frag_shader = &fragment;
        desc.color_attachment_formats = {TextureFormat::TEXTURE_FORMAT_RGBA16F};
        desc.depth_attachment_format = TextureFormat::TEXTURE_FORMAT_UNKNOW;
        desc.raster_state.cull_mode = graphics::CullMode::CULL_MODE_NONE;
        desc.binding_descs = {{0, sizeof(data::Vertex), false}};
        desc.attri_descs = {{0, 0, graphics::VertexFormat::VERTEX_FORMAT_TWO_FLOATS, offsetof(data::Vertex, position)}};
        desc.descriptor_binding_descs = {{
            {0, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM, ShaderStage::SHADER_STAGE_VERTEX},
            {1, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER, ShaderStage::SHADER_STAGE_VERTEX},
            {2, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER, ShaderStage::SHADER_STAGE_FRAGMENT},
        }};
        auto &blend = desc.blend_attachment_state;
        blend.blend_enabled = true;
        blend.src_color_blend_factor = graphics::BlendFactor::BLEND_FACTOR_ONE;
        blend.dst_color_blend_factor = graphics::BlendFactor::BLEND_FACTOR_ONE;
        blend.src_alpha_blend_factor = graphics::BlendFactor::BLEND_FACTOR_ZERO;
        blend.dst_alpha_blend_factor = graphics::BlendFactor::BLEND_FACTOR_ONE;

        data::MeshData quad;
        quad.vertices.resize(4);
        quad.vertices[0].position = {-1.f, -1.f, 0.f};
        quad.vertices[1].position = { 1.f, -1.f, 0.f};
        quad.vertices[2].position = { 1.f,  1.f, 0.f};
        quad.vertices[3].position = {-1.f,  1.f, 0.f};
        quad.indices = {0, 1, 2, 0, 2, 3};
        quad.sections = {{0, 6, 0}};
        pipeline_ = backend.CreatePipelineResource(desc);
        if (!pipeline_.IsValid()) return false;
        quad_ = backend.CreateMesh(quad);
        if (quad_.IsValid()) return true;
        Cleanup(backend);
        return false;
    }

    void ParticlePass::Cleanup(graphics::RenderBackend &backend)
    {
        if (quad_.IsValid()) backend.DestroyMesh(quad_);
        if (pipeline_.IsValid()) backend.DestroyPipelineResource(pipeline_);
        quad_ = {};
        pipeline_ = {};
        instances_.clear();
    }

    bool ParticlePass::PackVisible(const RenderCamera &camera, Packets packets)
    {
        instances_.clear();
        if (packets.empty()) return true;
        const auto frustum = Frustum::FromViewProjection(camera.GetViewProjectionMatrix());
        for (const auto &packet : packets)
        {
            if (!packet) return false;
            if (packet->samples.empty() || !frustum.Intersects(packet->world_bounds)) continue;
            if (packet->samples.size() > kMaxParticleInstances - instances_.size()) return false;
            for (const auto &sample : packet->samples)
            {
                // The sign selects flame coverage without increasing the std430 stride.
                const float size = packet->candle_flame ? -sample.half_size : sample.half_size;
                const auto &center = sample.center;
                const auto &rgb = sample.linear_rgb;
                instances_.push_back({{center.x_, center.y_, center.z_, size},
                                      {rgb.x_, rgb.y_, rgb.z_, sample.opacity}});
            }
        }
        return true;
    }

    ParticlePass::Result ParticlePass::Record(
        FrameContext &frame, const RenderCamera &camera, Vector2f jitter, Packets packets,
        const RenderTarget &gbuffer, const FullscreenPassResources &fullscreen,
        graphics::CommandRecorder &recorder)
    {
        return Record(frame, camera, jitter, packets, gbuffer.GetSampledDepthTexture(), fullscreen, recorder);
    }

    ParticlePass::Result ParticlePass::Record(
        FrameContext &frame, const RenderCamera &camera, Vector2f jitter, Packets packets,
        graphics::TextureHandle depth, const FullscreenPassResources &fullscreen,
        graphics::CommandRecorder &recorder)
    {
        if (!pipeline_.IsValid() || !quad_.IsValid() || !PackVisible(camera, packets)) return {};
        if (instances_.empty()) return {true};
        if (!depth.IsValid() || !fullscreen.LinearSampler().IsValid()) return {};
        auto camera_data = camera.GetCameraData();
        camera_data.proj = ApplyTemporalJitter(camera_data.proj.Transpose(), jitter).Transpose();
        const auto uniform = frame.AllocateUniform(camera_data);
        if (!uniform.IsValid()) return {};
        const auto storage = frame.UploadReadOnlyStorage(std::as_bytes(std::span{instances_}), 1);
        if (!storage.buffer.IsValid()) return {};
        const auto bindings = frame.AllocateResourceBindingSet(pipeline_, {0, {
            graphics::UniformBufferBinding{0, 0, uniform.buffer, uniform.offset, uniform.range},
            storage,
            graphics::SampledTextureBinding{0, 2, depth, fullscreen.LinearSampler()},
        }});
        if (!bindings.IsValid() || !recorder.BindPipeline(pipeline_)) return {};
        recorder.BindMesh(quad_);
        if (recorder.HasRecordingFailure() || !recorder.BindResourceBindings(pipeline_, bindings)) return {};
        const auto count = static_cast<uint32_t>(instances_.size());
        recorder.DrawIndexed(6, count);
        if (recorder.HasRecordingFailure()) return {};
        return {true, count, 1, count * sizeof(Instance)};
    }
}
