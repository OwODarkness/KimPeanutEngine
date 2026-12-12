#include "unlit_mesh_pass.h"
#include <cstring>

namespace kpengine::render
{
    using namespace graphics;
    namespace
    {
        constexpr auto color = TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM;
        constexpr auto depth = TextureFormat::TEXTURE_FORMAT_D24S8;
        constexpr auto matrix_size = 16 * sizeof(float);

        DescriptorSetHandle BindTexture(RenderBackend &backend, PipelineHandle pipeline,
                                        uint32_t set, TextureHandle image, SamplerHandle sampler)
        {
            return backend.CreateResourceBindingSet(pipeline,
                {set, {SampledTextureBinding{set, 0, image, sampler}}, true});
        }
    }

    bool UnlitMeshPass::Initialize(RenderBackend &backend, UnlitMeshProduct &product)
    {
        if (generation_ == backend.GetDeviceGeneration()) Cleanup(backend);
        // After context loss all handles of the old generation have expired.
        *this = {};
        generation_ = backend.GetDeviceGeneration();
        const auto api = backend.GetGraphicsAPI();
        for (auto *stage : {&product.vertex, &product.fragment, &product.fullscreen_vertex, &product.fullscreen_fragment})
            if (stage->api != api) return false;

        auto scene = FullscreenPassResources::DescribePipeline(product.vertex, product.fragment);
        scene.attri_descs[0].format = VertexFormat::VERTEX_FORMAT_THREE_FLOATS;
        scene.raster_state.cull_mode = CullMode::CULL_MODE_NONE;
        scene.color_attachment_formats = {color};
        scene.depth_attachment_format = depth;
        const DescriptorBindingDesc sampled{0, 1, DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
                                            ShaderStage::SHADER_STAGE_FRAGMENT};
        scene.descriptor_binding_descs = {
            {{0, 1, DescriptorType::DESCRIPTOR_TYPE_UNIFORM, ShaderStage::SHADER_STAGE_VERTEX}}, {sampled}};
        auto resolve = FullscreenPassResources::DescribePipeline(product.fullscreen_vertex, product.fullscreen_fragment);
        resolve.color_attachment_formats = {backend.GetPresentationColorFormat()};
        resolve.descriptor_binding_descs = {{sampled}};
        scene_ = backend.CreatePipelineResource(scene);
        resolve_ = backend.CreatePipelineResource(resolve);
        if (!scene_.IsValid() || !resolve_.IsValid() || !fullscreen_.Initialize(backend)) return false;
        mesh_ = backend.CreateMesh(product.mesh);
        transform_ = backend.CreateUniformBuffer(matrix_size);
        TextureSettings settings;
        settings.format = color;
        texture_ = backend.CreateTexture(product.texture, settings);
        SamplerSettings sampler;
        sampler.mag_filter = sampler.min_filter = SamplerFilterType::SAMPLER_FILTER_NEAREST;
        sampler_ = backend.CreateSampler(sampler);
        matrix_set_ = backend.CreateResourceBindingSet(scene_,
            {0, {UniformBufferBinding{0, 0, transform_, 0, matrix_size}}, true});
        material_set_ = BindTexture(backend, scene_, 1, texture_, sampler_);
        return mesh_.IsValid() && matrix_set_.IsValid() && material_set_.IsValid();
    }

    bool UnlitMeshPass::Resize(RenderBackend &backend, Extent2D extent)
    {
        if (!extent.width || !extent.height) return false;
        if (extent.width == extent_.width && extent.height == extent_.height) return true;
        RenderTargetDesc d{extent.width, extent.height};
        d.color_attachments.push_back({color});
        d.color_attachments[0].clear_color = {0.039f, 0.059f, 0.090f, 1.f};
        d.depth = RenderTargetDepthAttachment{depth};
        auto next = backend.CreateRenderTarget(d);
        if (!next.IsValid()) return false;
        auto set = BindTexture(backend, resolve_, 0, backend.GetRenderTargetColor(next), fullscreen_.LinearSampler());
        if (!set.IsValid())
        {
            backend.DestroyRenderTarget(next);
            return false;
        }
        if (resolve_set_.IsValid()) backend.DestroyResourceBindingSet(resolve_set_);
        if (target_.IsValid()) backend.DestroyRenderTarget(target_);
        target_ = next;
        resolve_set_ = set;
        extent_ = extent;
        return true;
    }

    bool UnlitMeshPass::Record(RenderBackend &backend, const std::array<float, 16> &transform)
    {
        auto *cmd = backend.GetCommandRecorder();
        if (!cmd || generation_ != backend.GetDeviceGeneration() || !Resize(backend, backend.GetRenderExtent()))
            return false;
        auto *mapped = backend.MapUniformBuffer(transform_, matrix_size);
        if (!mapped) return false;
        std::memcpy(mapped, transform.data(), matrix_size);
        backend.MarkUniformBufferRangeWritten(transform_, 0, matrix_size);
        if (!cmd->RequireRenderTargetUsage(target_, ResourceUsage::ColorAttachment,
                                           RenderTargetAttachmentScope::Colors(1)) ||
            !cmd->BeginRenderTarget(target_)) return false;
        bool ok = cmd->BindPipeline(scene_) && cmd->BindResourceBindings(scene_, matrix_set_) &&
                  cmd->BindResourceBindings(scene_, material_set_);
        if (ok)
        {
            cmd->BindMesh(mesh_);
            cmd->DrawIndexed();
        }
        cmd->EndRenderTarget();
        if (!ok || cmd->HasRecordingFailure() ||
            !cmd->RequireRenderTargetUsage(target_, ResourceUsage::Sampled, RenderTargetAttachmentScope::Colors(1)) ||
            !cmd->BeginPresentation()) return false;
        ok = cmd->BindPipeline(resolve_) && cmd->BindResourceBindings(resolve_, resolve_set_);
        if (ok)
        {
            cmd->BindMesh(fullscreen_.Mesh());
            cmd->DrawIndexed();
        }
        cmd->EndRenderTarget();
        return ok && !cmd->HasRecordingFailure();
    }

    void UnlitMeshPass::Cleanup(RenderBackend &backend)
    {
        if (generation_ == backend.GetDeviceGeneration())
        {
            for (auto set : {matrix_set_, material_set_, resolve_set_})
                if (set.IsValid()) backend.DestroyResourceBindingSet(set);
            if (target_.IsValid()) backend.DestroyRenderTarget(target_);
            if (sampler_.IsValid()) backend.DestroySampler(sampler_);
            if (texture_.IsValid()) backend.DestroyTexture(texture_);
            if (transform_.IsValid()) backend.DestroyBufferResource(transform_);
            if (mesh_.IsValid()) backend.DestroyMesh(mesh_);
            fullscreen_.Cleanup(backend);
            for (auto pipeline : {scene_, resolve_})
                if (pipeline.IsValid()) backend.DestroyPipelineResource(pipeline);
        }
        *this = {};
    }
}
