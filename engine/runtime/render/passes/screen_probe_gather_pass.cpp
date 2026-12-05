#include "screen_probe_gather_pass.h"
#include "asset/shader.h"
#include "asset/shader_program.h"
#include "render/frame_context.h"
#include "render/passes/fullscreen_pass_resources.h"
#include "render/prepared_render_asset_catalog.h"

namespace kpengine::render
{
    graphics::RenderTargetDesc ScreenProbeGatherPass::DescribeTarget(ScreenProbeTarget kind, uint32_t width, uint32_t height)
    {
        const auto extent = ScreenProbeLayout{width, height}.Extent(kind);
        graphics::RenderTargetDesc desc{}; desc.width = extent[0]; desc.height = extent[1];
        const auto add = [&](TextureFormat format) { desc.color_attachments.push_back({format,
            graphics::RenderTargetLoadOp::Clear, graphics::RenderTargetStoreOp::Store, {0, 0, 0, 0}}); };
        add(kind == ScreenProbeTarget::Mask ? TextureFormat::TEXTURE_FORMAT_R8_UNORM : TextureFormat::TEXTURE_FORMAT_RGBA16F);
        if (kind == ScreenProbeTarget::Anchors) add(TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM);
        if (kind == ScreenProbeTarget::Radiance) add(TextureFormat::TEXTURE_FORMAT_RGBA16F);
        return desc;
    }

    bool ScreenProbeGatherPass::PrepareResources(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets, bool world)
    {
        if (backend.GetCapabilities().max_sampled_textures_per_shader_stage < 11) return false;
        if (!sampler_.IsValid())
        {
            graphics::SamplerSettings settings{};
            settings.min_filter = settings.mag_filter = graphics::SamplerFilterType::SAMPLER_FILTER_NEAREST;
            settings.mipmap_mode = graphics::SamplerMipmapMode::SAMPLER_MIPMAP_MODE_NEAREST;
            settings.enable_anisotropy = false; sampler_ = backend.CreateSampler(settings);
        }
        if (!sampler_.IsValid()) return false;
        constexpr std::array programs{BuiltInRenderAsset::ScreenProbePlaceProgram, BuiltInRenderAsset::ScreenProbeTraceProgram,
            BuiltInRenderAsset::ScreenProbeFilterProgram, BuiltInRenderAsset::ScreenProbeIntegrateProgram,
            BuiltInRenderAsset::ScreenProbeGatherProgram, BuiltInRenderAsset::ScreenProbeMaskProgram};
        constexpr std::array<uint32_t, 6> textures{3, 10, 1, 3, 9, 1};
        constexpr std::array targets{ScreenProbeTarget::Anchors, ScreenProbeTarget::Radiance, ScreenProbeTarget::Filtered,
            ScreenProbeTarget::Coefficients, ScreenProbeTarget::Coefficients, ScreenProbeTarget::Mask};
        for (size_t stage = 0; stage < pipelines_.size(); ++stage)
        {
            const bool world_stage=world && stage==static_cast<size_t>(ScreenProbeStage::Gather);
            auto &pipeline=world_stage?world_gather_:pipelines_[stage];
            if (pipeline.IsValid()) continue;
            const auto program = assets.Get<asset::ShaderProgramResource>(assets.GetBuiltIn(world_stage?BuiltInRenderAsset::WorldGiGatherProgram:programs[stage]));
            if (!program) return false;
            const auto vertex = assets.Get<asset::ShaderResource>(program->GetData(ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL));
            const auto fragment = assets.Get<asset::ShaderResource>(program->GetData(ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL));
            if (!vertex || !fragment || !vertex->data || !fragment->data ||
                vertex->status != asset::ShaderStatus::Ready || fragment->status != asset::ShaderStatus::Ready) return false;
            auto desc = FullscreenPassResources::DescribePipeline(*vertex->data, *fragment->data);
            desc.color_attachment_formats.clear();
            for (const auto &attachment : DescribeTarget(targets[stage], 1, 1).color_attachments)
                desc.color_attachment_formats.push_back(attachment.format);
            if (stage == static_cast<size_t>(ScreenProbeStage::Gather)) desc.color_attachment_formats.assign(3, TextureFormat::TEXTURE_FORMAT_RGBA16F);
            desc.descriptor_binding_descs.resize(1);
            for (uint32_t binding = 0; binding < textures[stage]+(world_stage?1u:0u); ++binding)
                desc.descriptor_binding_descs[0].push_back({binding, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER, ShaderStage::SHADER_STAGE_FRAGMENT});
            desc.descriptor_binding_descs[0].push_back({textures[stage]+(world_stage?1u:0u), 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM, ShaderStage::SHADER_STAGE_FRAGMENT});
            pipeline = backend.CreatePipelineResource(desc);
            if (!pipeline.IsValid()) return false;
        }
        return true;
    }

    bool ScreenProbeGatherPass::EnsureTargets(graphics::RenderBackend &backend, uint32_t width, uint32_t height)
    {
        if (!ScreenProbeLayout{width, height}.Valid()) return false;
        if (layout_.width == width && layout_.height == height && targets_.back() && targets_.back()->IsValid()) return true;
        if (targets_.front()) backend.WaitIdle();
        for (size_t i = 0; i < targets_.size(); ++i)
        {
            if (!targets_[i]) targets_[i] = std::make_unique<RenderTarget>();
            targets_[i]->Initialize(backend, DescribeTarget(static_cast<ScreenProbeTarget>(i), width, height));
            if (!targets_[i]->IsValid()) { layout_ = {}; return false; }
        }
        layout_ = {width, height}; return true;
    }

    void ScreenProbeGatherPass::Cleanup(graphics::RenderBackend &backend)
    {
        if (world_gather_.IsValid()) backend.DestroyPipelineResource(world_gather_); world_gather_={};
        for (auto &pipeline : pipelines_) { if (pipeline.IsValid()) backend.DestroyPipelineResource(pipeline); pipeline = {}; }
        if (sampler_.IsValid()) backend.DestroySampler(sampler_); sampler_ = {};
        for (auto &target : targets_) { if (target) target->Cleanup(); target.reset(); }
        layout_ = {}; phase_ = UINT32_MAX;
    }

    bool ScreenProbeGatherPass::Record(ScreenProbeStage stage, FrameContext &frame, const RenderCamera &camera,
        Vector2f jitter, const ScreenProbeInputs &inputs, const ScreenSpaceGiSettings &settings,
        const FullscreenPassResources &fullscreen, graphics::CommandRecorder &recorder)
    {
        const auto index = static_cast<size_t>(stage);
        if(index>=pipelines_.size())return false;
        const auto pipeline=stage==ScreenProbeStage::Gather&&inputs.world?world_gather_:pipelines_[index];
        if (index >= pipelines_.size() || !pipeline.IsValid() || !sampler_.IsValid() ||
            !fullscreen.IsReady() || !inputs.output || !inputs.output->IsValid() || !settings.Valid()) return false;
        struct alignas(16) Constants
        {
            ScreenTraceConstants trace;
            Vector4f probe_extent, output_extent;
            std::array<Vector4f, ScreenProbeLayout::DirectionCount> directions;
            std::array<Vector4f, 3> normalization;
        };
        static_assert(sizeof(Constants) == 4448);
        if (phase_ != settings.phase) { directions_ = MakeScreenProbeDirections(settings.phase); phase_ = settings.phase; }
        auto trace = MakeScreenTraceConstants(camera, jitter, layout_.width, layout_.height);
        trace.trace_settings = {float(settings.rays), float(settings.steps), settings.distance, settings.enabled ? 1.f : 0.f};
        trace.policy.w_ = settings.reference_traversal ? 1.f : 0.f;
        if (stage == ScreenProbeStage::Trace && (!inputs.gbuffer || !SetScreenTraceDepthLevels(trace, *inputs.gbuffer, inputs.depths))) return false;
        const auto uniform = frame.AllocateUniform(Constants{trace,
            {float(layout_.Columns()), float(layout_.Rows()), float(ScreenProbeLayout::TileSize), float(ScreenProbeLayout::DirectionSize)},
            {float(inputs.output->GetWidth()), float(inputs.output->GetHeight()), float(index), settings.enabled ? 1.f : 0.f},
            directions_.samples, directions_.normalization});
        if (!uniform.IsValid()) return false;
        graphics::ResourceBindingSetDesc bindings; uint32_t binding = 0;
        const auto add = [&](const RenderTarget *target, uint32_t attachment = 0) {
            if (!target || !target->IsValid() || attachment >= target->GetColorAttachmentCount()) return false;
            bindings.bindings.push_back(graphics::SampledTextureBinding{0, binding++, target->GetColorAttachmentTexture(attachment), sampler_}); return true;
        };
        bool valid = true;
        switch (stage)
        {
        case ScreenProbeStage::Place: valid = add(inputs.depths[0]) && add(inputs.gbuffer, 1) && add(inputs.gbuffer, 5); break;
        case ScreenProbeStage::Trace:
            for (const auto *depth : inputs.depths) valid = valid && add(depth);
            valid = valid && add(inputs.gbuffer, 1) && add(inputs.gbuffer, 5) && add(inputs.anchors) &&
                add(inputs.anchors, 1) && add(inputs.lighting, 1) && add(inputs.lighting, 2); break;
        case ScreenProbeStage::Filter: valid = add(inputs.radiance); break;
        case ScreenProbeStage::Integrate: valid = add(inputs.filtered) && add(inputs.radiance, 1) && add(inputs.anchors); break;
        case ScreenProbeStage::Gather:
            valid = add(inputs.gbuffer, 1) && add(inputs.gbuffer, 5) && add(inputs.gbuffer) && add(inputs.gbuffer, 2) &&
                add(inputs.depths[0]) && add(inputs.lighting, 2) && add(inputs.anchors) && add(inputs.anchors, 1) && add(inputs.coefficients); break;
        case ScreenProbeStage::Mask: valid = add(inputs.raw); break;
        default: return false;
        }
        if (stage==ScreenProbeStage::Gather && inputs.world) valid=valid&&add(inputs.world);
        if (!valid) return false;
        bindings.bindings.push_back(graphics::UniformBufferBinding{0, binding, uniform.buffer, uniform.offset, uniform.range});
        const auto set = frame.AllocateResourceBindingSet(pipeline, bindings);
        if (!set.IsValid() || !recorder.BindPipeline(pipeline)) return false;
        recorder.BindMesh(fullscreen.Mesh());
        if (!recorder.BindResourceBindings(pipeline, set)) return false;
        recorder.DrawIndexed(); return true;
    }
}
