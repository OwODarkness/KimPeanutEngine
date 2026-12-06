#include "render_resource_resolver.h"

#include <algorithm>
#include <cstddef>

#include "asset/shader.h"
#include "asset/shader_program.h"
#include "asset/texture.h"
#include "data/mesh.h"
#include "data/texture_mipmap.h"
#include "graphics/backend/common/render_backend.h"
#include "graphics/backend/common/sampler.h"
#include "graphics/backend/common/texture.h"

namespace kpengine::render
{
    namespace
    {
        constexpr uint64_t kDefaultPipelineStateLayoutSignature = 1;

        bool IsSupportedMaterialPass(MaterialPass pass)
        {
            return pass == MaterialPass::Scene || pass == MaterialPass::GBuffer;
        }
    }

    RenderResourceResolver::RenderResourceResolver(graphics::RenderBackend &backend,
                                                     const PreparedRenderAssetCatalog &prepared_assets)
        : clusters_(backend), backend_(&backend), prepared_assets_(&prepared_assets)
    {
    }

    graphics::PipelineHandle RenderResourceResolver::GetOrCreateDefaultPipeline(
        asset::AssetID program_id, const asset::ShaderProgramResource &program,
        const MaterialPipelineState *material_state, bool bindless_texture_table_compatible,
        MaterialPass pass)
    {
        const uint64_t state_signature = material_state
                                             ? kDefaultPipelineStateLayoutSignature |
                                                   (static_cast<uint64_t>(material_state->blend_mode) << 8) |
                                                   (static_cast<uint64_t>(material_state->cull_mode) << 16) |
                                                   (static_cast<uint64_t>(material_state->double_sided) << 24)
                                             : kDefaultPipelineStateLayoutSignature;
        const uint64_t binding_model_signature = bindless_texture_table_compatible ? (1ull << 32) : 0;
        const uint64_t pass_signature = static_cast<uint64_t>(pass) << 40;
        const PipelineCacheKey key{program_id.Pack(), backend_->GetGraphicsAPI(),
                                   state_signature | binding_model_signature | pass_signature};
        const auto existing = pipeline_cache_.find(key);
        if (existing != pipeline_cache_.end())
        {
            return existing->second;
        }

        graphics::PipelineDesc desc{};
        if (!BuildDefaultPipelineDesc(program, desc, material_state,
                                      bindless_texture_table_compatible, pass))
        {
            return {};
        }

        const graphics::PipelineHandle handle = backend_->CreatePipelineResource(desc);
        if (handle.IsValid())
        {
            pipeline_cache_.emplace(key, handle);
        }
        return handle;
    }

    graphics::MeshHandle RenderResourceResolver::GetOrCreateMesh(
        asset::AssetID asset_id, const data::MeshData &data)
    {
        const uint64_t key = asset_id.Pack();
        const auto existing = mesh_cache_.find(key);
        if (existing != mesh_cache_.end())
        {
            return existing->second;
        }

        const graphics::MeshHandle handle = backend_->CreateMesh(data);
        if (handle.IsValid())
        {
            mesh_cache_.emplace(key, handle);
            if(const auto product=prepared_assets_->FindClusterProduct(asset_id)) clusters_.Register(handle,*product);
            mesh_sections_.emplace(handle, data.sections);

            uint32_t triangle_count = 0;
            if (data.sections.empty())
            {
                triangle_count = static_cast<uint32_t>(data.indices.size()) / 3U;
            }
            else
            {
                for (const data::MeshSection &section : data.sections)
                {
                    triangle_count += section.index_count / 3U;
                }
            }
            mesh_triangle_counts_.emplace(handle, triangle_count);
        }
        return handle;
    }

    graphics::PipelineHandle RenderResourceResolver::GetOrCreateComputePipeline(
        asset::AssetID program_id, const graphics::ComputePipelineDesc &desc)
    {
        uint64_t layout = 14695981039346656037ull;
        const auto add = [&](uint64_t value) { layout = (layout ^ value) * 1099511628211ull; };
        for (const auto &set : desc.descriptor_binding_descs)
        {
            add(set.size());
            for (const auto &binding : set)
            {
                add(binding.binding); add(binding.descriptor_count);
                add(static_cast<uint64_t>(binding.descriptor_type));
                add(static_cast<uint64_t>(binding.stage_flag)); add(static_cast<uint64_t>(binding.storage_access));
            }
        }
        const PipelineCacheKey key{program_id.Pack(), backend_->GetGraphicsAPI(), layout | (1ull << 63)};
        if (const auto found = pipeline_cache_.find(key); found != pipeline_cache_.end()) return found->second;
        const auto pipeline = backend_->CreateComputePipelineResource(desc);
        if (pipeline.IsValid()) pipeline_cache_.emplace(key, pipeline);
        return pipeline;
    }

    uint32_t RenderResourceResolver::GetMeshTriangleCount(graphics::MeshHandle mesh) const
    {
        const auto it = mesh_triangle_counts_.find(mesh);
        return it != mesh_triangle_counts_.end() ? it->second : 0U;
    }

    const std::vector<data::MeshSection> *RenderResourceResolver::FindMeshSections(
        graphics::MeshHandle mesh) const
    {
        const auto it = mesh_sections_.find(mesh);
        return it != mesh_sections_.end() ? &it->second : nullptr;
    }

    TextureBinding RenderResourceResolver::GetOrCreateTextureBinding(
        asset::AssetID asset_id, const data::TextureData &data,
        MaterialTextureColorSpace color_space, const MaterialSamplerDesc *sampler_desc,
        TextureCacheVariant variant)
    {
        // The same LDR asset can be sampled as sRGB (base color) and linear
        // (normal/metallic/roughness/occlusion), while HDR assets retain their
        // imported RGBA16F format. Each resolved format needs its own GPU image.
        TextureFormat format = (data.format == TextureFormat::TEXTURE_FORMAT_RGBA16F || data.format == TextureFormat::TEXTURE_FORMAT_RG32F)
                                   ? data.format
                                   : color_space == MaterialTextureColorSpace::Linear
                                         ? TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM
                                         : TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB;
        // A cooked block payload is already in the GPU sampling format. Do
        // not reinterpret it as RGBA8 or expand it on the runtime path. A
        // profile-specific portable product must be selected by the Asset
        // package/profile layer when the backend lacks this format.
        if (data::IsTextureFormatBlockCompressed(data.format))
        {
            if (!backend_->GetCapabilities().SupportsTextureFormat(data.format))
            {
                return {};
            }
            format = data.format;
        }
        const TextureCacheKey key{asset_id, format, variant, data.first_resident_mip};
        const auto existing = texture_cache_.find(key);
        graphics::TextureHandle texture;
        if (existing != texture_cache_.end())
        {
            texture = existing->second;
        }
        else
        {
            graphics::TextureSettings settings = DefaultTextureSettings();
            settings.format = format;
            texture = backend_->CreateTexture(data, settings);
            if (texture.IsValid())
            {
                for (auto it = texture_cache_.begin(); it != texture_cache_.end();)
                {
                    const TextureCacheKey &old_key = it->first;
                    if (old_key.asset_id == asset_id && old_key.format == format &&
                        old_key.variant == variant &&
                        old_key.first_resident_mip > key.first_resident_mip)
                    {
                        // The replacement is recorded later in this same frame, so
                        // the last frame that could still reference the retired
                        // texture is the one before this. Destroying it needs that
                        // frame's submission fence waited, and one frame waits only
                        // its own slot, so the window is frames-in-flight plus one:
                        // by then every slot has been waited since that frame.
                        retired_textures_.push_back({
                            it->second,
                            texture_cache_bytes_[old_key],
                            std::max(1U, backend_->GetFramesInFlight()) + 1});
                        texture_cache_bytes_.erase(old_key);
                        it = texture_cache_.erase(it);
                        continue;
                    }
                    ++it;
                }
                texture_cache_.emplace(key, texture);
                const uint64_t bytes = static_cast<uint64_t>(data.GetTotalByteCount());
                texture_cache_bytes_.emplace(key, bytes);
                resident_texture_bytes_ += bytes;
            }
        }
        if (!texture.IsValid())
        {
            return {};
        }
        return {texture, sampler_desc ? GetOrCreateSampler(*sampler_desc) : GetOrCreateDefaultSampler()};
    }

    GeometryDiagnosticView RenderResourceResolver::SetGeometryDiagnosticView(GeometryDiagnosticView view)
    {
        if(view==GeometryDiagnosticView::Clusters && backend_->GetCapabilities().SupportsComputeIndirect() &&
            prepared_assets_->HasClusterProducts())
            return geometry_diagnostic_view_=GeometryDiagnosticView::Clusters;
        geometry_diagnostic_view_ = view == GeometryDiagnosticView::Triangles &&
            backend_->GetCapabilities().fragment_primitive_id
            ? GeometryDiagnosticView::Triangles : GeometryDiagnosticView::Lit;
        return geometry_diagnostic_view_;
    }

    MaterialResolution RenderResourceResolver::ResolveTemplate(MaterialTemplateHandle handle,
                                                                const MaterialTemplateDesc &desc)
    {
        auto program = prepared_assets_->Get<asset::ShaderProgramResource>(desc.shader_program);
        if (!program)
        {
            return {MaterialResourceState::Pending, "shader program asset is not loaded"};
        }

        const bool use_bindless_pipeline = desc.bindless_texture_table_compatible &&
                                           backend_->GetCapabilities().SupportsBindlessTextures();
        const asset::ShaderProgramVariant variant = use_bindless_pipeline
                                                        ? asset::ShaderProgramVariant::Bindless
                                                        : asset::ShaderProgramVariant::Bound;
        const auto shader_for_stage = [this, &program, variant](ShaderStage stage)
        {
            const asset::AssetID shader_id = program->GetData(
                stage, ShaderFormat::SHADER_FORMAT_GLSL, variant);
            return prepared_assets_->Get<asset::ShaderResource>(shader_id);
        };
        const auto vert_shader = shader_for_stage(ShaderStage::SHADER_STAGE_VERTEX);
        const auto frag_shader = shader_for_stage(ShaderStage::SHADER_STAGE_FRAGMENT);
        if (!vert_shader || !frag_shader || !vert_shader->data || !frag_shader->data ||
            vert_shader->status != asset::ShaderStatus::Ready ||
            frag_shader->status != asset::ShaderStatus::Ready)
        {
            return {MaterialResourceState::Failed, "shader program is not prepared"};
        }
        // A pipeline per compatible pass with a registered builder. Passes that
        // have no builder yet (ShadowDepth until D4) are skipped, not failed —
        // the template stays resolvable for the passes it can actually run in.
        std::unordered_map<MaterialPass, graphics::PipelineHandle> pipelines;
        for (MaterialPass pass : desc.compatible_passes)
        {
            if (!IsSupportedMaterialPass(pass))
            {
                continue;
            }
            const graphics::PipelineHandle pipeline = GetOrCreateDefaultPipeline(
                desc.shader_program, *program, &desc.pipeline_state, use_bindless_pipeline, pass);
            if (!pipeline.IsValid())
            {
                return {MaterialResourceState::Failed, "pipeline creation failed"};
            }
            pipelines.emplace(pass, pipeline);
            if (pass == MaterialPass::GBuffer && !use_bindless_pipeline &&
                desc.pipeline_state.blend_mode == MaterialBlendMode::Opaque &&
                program->GetData(ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL,
                                 asset::ShaderProgramVariant::Instanced).IsValid() &&
                program->GetData(ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL,
                                 asset::ShaderProgramVariant::Instanced).IsValid())
            {
                const auto instanced = GetOrCreateDefaultPipeline(desc.shader_program, *program,
                    &desc.pipeline_state, false, MaterialPass::GBufferInstanced);
                if (instanced.IsValid()) pipelines.emplace(MaterialPass::GBufferInstanced, instanced);
            }
        }
        if (pipelines.empty())
        {
            return {MaterialResourceState::Failed, "no compatible pass pipeline could be created"};
        }
        cluster_gpu_pipelines_.erase(handle);
        if(backend_->GetCapabilities().SupportsComputeIndirect() && desc.shader_program==prepared_assets_->GetBuiltIn(BuiltInRenderAsset::ClusterPbrSourceProgram) && desc.shading_model==MaterialShadingModel::StandardPbr &&
            desc.pipeline_state.blend_mode==MaterialBlendMode::Opaque && !use_bindless_pipeline)
        {
            std::array<graphics::PipelineHandle,3> variants{};
            const std::array roles{BuiltInRenderAsset::ClusterGpuRasterProgram,BuiltInRenderAsset::ClusterGpuClustersProgram,BuiltInRenderAsset::ClusterGpuTrianglesProgram};
            for(size_t i=0;i<3;++i)
            {
                if(i==2&&!backend_->GetCapabilities().fragment_primitive_id)continue;
                const auto id=prepared_assets_->GetBuiltIn(roles[i]);const auto program=prepared_assets_->Get<asset::ShaderProgramResource>(id);
                if(!program)continue;
                const PipelineCacheKey key{id.Pack(),backend_->GetGraphicsAPI(),0x4347340000000000ull|uint64_t(desc.pipeline_state.double_sided)|(uint64_t(desc.pipeline_state.cull_mode)<<8)};
                if(const auto old=pipeline_cache_.find(key);old!=pipeline_cache_.end())variants[i]=old->second;
                else{graphics::PipelineDesc gpu;if(BuildDefaultPipelineDesc(*program,gpu,&desc.pipeline_state,false,MaterialPass::GBuffer,true))
                    {variants[i]=backend_->CreatePipelineResource(gpu);if(variants[i].IsValid())pipeline_cache_.emplace(key,variants[i]);}}
            }
            if(variants[0].IsValid())cluster_gpu_pipelines_.emplace(handle,variants);
        }
        triangle_pipelines_.erase(handle);
        cluster_pipelines_.erase(handle);
        if (backend_->GetCapabilities().SupportsComputeIndirect() &&
            desc.shading_model == MaterialShadingModel::StandardPbr &&
            desc.pipeline_state.blend_mode == MaterialBlendMode::Opaque && !use_bindless_pipeline)
        {
            const auto id=prepared_assets_->GetBuiltIn(BuiltInRenderAsset::GeometryClustersProgram);
            const auto diagnostic=prepared_assets_->Get<asset::ShaderProgramResource>(id);
            if(diagnostic && pipelines.contains(MaterialPass::GBuffer))
            {
                const auto alternate=GetOrCreateDefaultPipeline(id,*diagnostic,&desc.pipeline_state,false,MaterialPass::GBuffer);
                if(alternate.IsValid())cluster_pipelines_[handle].emplace(MaterialPass::GBuffer,alternate);
            }
        }
        if (backend_->GetCapabilities().fragment_primitive_id &&
            desc.shading_model == MaterialShadingModel::StandardPbr &&
            desc.pipeline_state.blend_mode == MaterialBlendMode::Opaque && !use_bindless_pipeline)
        {
            const auto id = prepared_assets_->GetBuiltIn(BuiltInRenderAsset::GeometryTrianglesProgram);
            const auto diagnostic = prepared_assets_->Get<asset::ShaderProgramResource>(id);
            if (diagnostic)
            {
                for (const auto &[pass, pipeline] : pipelines)
                {
                    if (pass != MaterialPass::GBuffer && pass != MaterialPass::GBufferInstanced) continue;
                    const auto alternate = GetOrCreateDefaultPipeline(id, *diagnostic,
                        &desc.pipeline_state, false, pass);
                    if (alternate.IsValid()) triangle_pipelines_[handle].emplace(pass, alternate);
                }
            }
        }
        material_pipelines_[handle] = std::move(pipelines);
        return {MaterialResourceState::Ready, {}};
    }

    MaterialResolution RenderResourceResolver::ResolveInstance(MaterialInstanceHandle handle,
        const MaterialTemplateDesc &desc,
        const std::vector<MaterialParameterValue> &effective_values)
    {
        ReleaseInstance(handle);
        material_texture_bindings_.erase(handle);
        ResolvedMaterialTextureBindings bindings;
        for (uint32_t parameter_id = 0; parameter_id < effective_values.size(); ++parameter_id)
        {
            const MaterialParameterValue &value = effective_values[parameter_id];
            const auto *texture_value = std::get_if<MaterialTextureSamplerValue>(&value);
            if (!texture_value)
            {
                continue;
            }
            asset::AssetID selected_texture_asset = texture_value->texture_asset;
            if (texture_value->block_compressed_texture_asset.IsValid())
            {
                const auto block_texture = prepared_assets_->Get<asset::TextureResource>(
                    texture_value->block_compressed_texture_asset);
                if (block_texture && block_texture->data &&
                    data::IsTextureFormatBlockCompressed(block_texture->data->format) &&
                    backend_->GetCapabilities().SupportsTextureFormat(block_texture->data->format))
                {
                    selected_texture_asset = texture_value->block_compressed_texture_asset;
                }
            }
            auto texture = prepared_assets_->Get<asset::TextureResource>(selected_texture_asset);
            if (!texture || !texture->data)
            {
                return {MaterialResourceState::Pending, "material texture asset is not loaded"};
            }
            tracked_texture_resources_[selected_texture_asset.Pack()] = texture;
            texture->StartFullResolutionLoad();
            std::shared_ptr<const data::TextureData> resolved_data = texture->data;
            if (const auto full_resolution = texture->TryGetFullResolutionData())
            {
                resolved_data = full_resolution;
            }
            active_texture_mips_[selected_texture_asset.Pack()] =
                resolved_data->first_resident_mip;
            const TextureBinding binding =
                GetOrCreateTextureBinding(selected_texture_asset, *resolved_data,
                                          texture_value->color_space, &texture_value->sampler);
            if (!binding.texture.IsValid() || !binding.sampler.IsValid())
            {
                return {MaterialResourceState::Failed, "material texture binding creation failed"};
            }
            bindings.textures.emplace(parameter_id, binding);
        }
        if (desc.bindless_texture_table_compatible &&
            backend_->GetCapabilities().SupportsBindlessTextures())
        {
            bool acquired_all_slots = true;
            for (const auto &[parameter_id, binding] : bindings.textures)
            {
                const graphics::BindlessTextureHandle slot =
                    backend_->AcquireBindlessTexture(binding.texture, binding.sampler);
                if (!slot.IsValid())
                {
                    acquired_all_slots = false;
                    break;
                }
                bindings.bindless_slots.emplace(parameter_id, slot);
            }
            if (acquired_all_slots)
            {
                bindings.uses_bindless_textures = true;
            }
            else
            {
                for (const auto &[parameter_id, slot] : bindings.bindless_slots)
                {
                    (void)parameter_id;
                    backend_->ReleaseBindlessTexture(slot);
                }
                bindings.bindless_slots.clear();
            }
        }
        if (backend_->GetCapabilities().SupportsBindlessTextures())
        {
            if (bindings.uses_bindless_textures)
            {
                bindings.ray_tracing_bindless_slots = bindings.bindless_slots;
            }
            else
            {
                for (const auto &[parameter_id, binding] : bindings.textures)
                {
                    const graphics::BindlessTextureHandle slot =
                        backend_->AcquireBindlessTexture(binding.texture, binding.sampler);
                    if (slot.IsValid())
                    {
                        bindings.ray_tracing_bindless_slots.emplace(parameter_id, slot);
                    }
                }
            }
        }
        material_texture_bindings_[handle] = std::move(bindings);
        return {MaterialResourceState::Ready, {}};
    }

    graphics::PipelineHandle RenderResourceResolver::FindClusterGpuPipeline(MaterialTemplateHandle handle) const
    {
        const auto i=cluster_gpu_pipelines_.find(handle);if(i==cluster_gpu_pipelines_.end())return {};
        const auto mode=geometry_diagnostic_view_==GeometryDiagnosticView::Clusters?1:geometry_diagnostic_view_==GeometryDiagnosticView::Triangles?2:0;
        return i->second[mode];
    }

    void RenderResourceResolver::ReleaseTemplate(MaterialTemplateHandle handle)
    {
        material_pipelines_.erase(handle);
        cluster_gpu_pipelines_.erase(handle);
        triangle_pipelines_.erase(handle);
        cluster_pipelines_.erase(handle);
    }

    void RenderResourceResolver::ReleaseInstance(MaterialInstanceHandle handle)
    {
        const auto found = material_texture_bindings_.find(handle);
        if (found == material_texture_bindings_.end())
        {
            return;
        }
        if (backend_)
        {
            for (const auto &[parameter_id, slot] : found->second.bindless_slots)
            {
                (void)parameter_id;
                backend_->ReleaseBindlessTexture(slot);
            }
            if (!found->second.uses_bindless_textures)
            {
                for (const auto &[parameter_id, slot] :
                     found->second.ray_tracing_bindless_slots)
                {
                    (void)parameter_id;
                    backend_->ReleaseBindlessTexture(slot);
                }
            }
        }
        material_texture_bindings_.erase(found);
    }

    graphics::PipelineHandle RenderResourceResolver::FindMaterialPipeline(
        MaterialTemplateHandle handle, MaterialPass pass) const
    {
        if(geometry_diagnostic_view_==GeometryDiagnosticView::Clusters)
        {
            const auto diagnostic=cluster_pipelines_.find(handle);
            if(diagnostic!=cluster_pipelines_.end())
            {
                const auto selected=diagnostic->second.find(pass);
                if(selected!=diagnostic->second.end())return selected->second;
            }
        }
        if (geometry_diagnostic_view_ == GeometryDiagnosticView::Triangles)
        {
            const auto diagnostic = triangle_pipelines_.find(handle);
            if (diagnostic != triangle_pipelines_.end())
            {
                const auto selected = diagnostic->second.find(pass);
                if (selected != diagnostic->second.end()) return selected->second;
            }
        }
        const auto it = material_pipelines_.find(handle);
        if (it == material_pipelines_.end())
        {
            return {};
        }
        const auto pass_it = it->second.find(pass);
        return pass_it != it->second.end() ? pass_it->second : graphics::PipelineHandle{};
    }

    const RenderResourceResolver::ResolvedMaterialTextureBindings *
    RenderResourceResolver::FindTextureBindings(MaterialInstanceHandle handle) const
    {
        const auto it = material_texture_bindings_.find(handle);
        return it != material_texture_bindings_.end() ? &it->second : nullptr;
    }

    bool RenderResourceResolver::UsesBindlessTextures(MaterialInstanceHandle handle) const
    {
        const auto *bindings = FindTextureBindings(handle);
        return bindings && bindings->uses_bindless_textures;
    }

    RenderProfileTextureMetrics RenderResourceResolver::GetTextureMetrics() const
    {
        RenderProfileTextureMetrics metrics = prepared_assets_ != nullptr
                                                  ? prepared_assets_->GetTextureMetrics()
                                                  : RenderProfileTextureMetrics{};
        metrics.resident_bytes = resident_texture_bytes_;
        for (const auto &[packed_id, weak_texture] : tracked_texture_resources_)
        {
            const auto texture = weak_texture.lock();
            if (!texture)
            {
                continue;
            }
            if (!texture->SupportsFullResolutionLoad())
            {
                continue;
            }
            const auto full_resolution = texture->TryGetFullResolutionData();
            const auto active = active_texture_mips_.find(packed_id);
            if (!full_resolution || active == active_texture_mips_.end() ||
                active->second != full_resolution->first_resident_mip)
            {
                ++metrics.tracked_residency_incomplete_count;
            }
        }
        metrics.tracked_residency_complete =
            metrics.tracked_residency_incomplete_count == 0;
        return metrics;
    }

    bool RenderResourceResolver::PollTextureResidency()
    {
        bool changed = false;
        for (const auto &[packed_id, weak_texture] : tracked_texture_resources_)
        {
            const auto texture = weak_texture.lock();
            if (!texture)
            {
                continue;
            }
            const auto full_resolution = texture->TryGetFullResolutionData();
            const auto active = active_texture_mips_.find(packed_id);
            if (full_resolution && active != active_texture_mips_.end() &&
                full_resolution->first_resident_mip < active->second)
            {
                changed = true;
            }
        }
        return changed;
    }

    bool RenderResourceResolver::TickRetiredTextures()
    {
        bool invalidate_now = false;
        for (RetiredTexture &retired : retired_textures_)
        {
            if (retired.frames_remaining > 0)
            {
                --retired.frames_remaining;
            }
            if (retired.frames_remaining == 0 && !retired.bindings_invalidated)
            {
                // First window elapsed. Open the second, during which each slot
                // drops its cached bindings at its own Begin, and report that the
                // caller must ask for that now.
                retired.bindings_invalidated = true;
                retired.frames_remaining = std::max(1U, backend_->GetFramesInFlight()) + 1;
                invalidate_now = true;
            }
        }
        return invalidate_now;
    }

    bool RenderResourceResolver::DestroyRetiredTextures()
    {
        if (!backend_)
        {
            return false;
        }
        bool destroyed_any = false;
        for (auto it = retired_textures_.begin(); it != retired_textures_.end();)
        {
            if (!it->bindings_invalidated || it->frames_remaining != 0)
            {
                ++it;
                continue;
            }
            backend_->DestroyTexture(it->handle);
            resident_texture_bytes_ = resident_texture_bytes_ >= it->bytes
                                          ? resident_texture_bytes_ - it->bytes
                                          : 0;
            destroyed_any = true;
            it = retired_textures_.erase(it);
        }
        return destroyed_any;
    }

    void RenderResourceResolver::Cleanup()
    {
        if(backend_)gpu_clusters_.Cleanup(*backend_);
        clusters_.Cleanup();
        if (!backend_)
        {
            return;
        }

        std::vector<MaterialInstanceHandle> instances;
        instances.reserve(material_texture_bindings_.size());
        for (const auto &[instance, bindings] : material_texture_bindings_)
        {
            (void)bindings;
            instances.push_back(instance);
        }
        for (MaterialInstanceHandle instance : instances)
        {
            ReleaseInstance(instance);
        }
        for (const auto &[key, handle] : mesh_cache_)
        {
            (void)key;
            backend_->DestroyMesh(handle);
        }
        mesh_cache_.clear();
        mesh_triangle_counts_.clear();
        mesh_sections_.clear();
        for (const auto &[key, handle] : texture_cache_)
        {
            (void)key;
            backend_->DestroyTexture(handle);
        }
        texture_cache_.clear();
        texture_cache_bytes_.clear();
        for (const RetiredTexture &retired : retired_textures_)
        {
            backend_->DestroyTexture(retired.handle);
        }
        retired_textures_.clear();
        resident_texture_bytes_ = 0;
        if (default_sampler_handle_.IsValid())
        {
            backend_->DestroySampler(default_sampler_handle_);
            default_sampler_handle_ = {};
        }
        for (const auto &[key, handle] : pipeline_cache_)
        {
            (void)key;
            backend_->DestroyPipelineResource(handle);
        }
        pipeline_cache_.clear();
        for (const auto &[key, handle] : material_sampler_cache_)
        {
            (void)key;
            backend_->DestroySampler(handle);
        }
        material_sampler_cache_.clear();
        backend_ = nullptr;
        prepared_assets_ = nullptr;
        material_pipelines_.clear();
        triangle_pipelines_.clear();
        cluster_pipelines_.clear();
        cluster_gpu_pipelines_.clear();
        geometry_diagnostic_view_ = GeometryDiagnosticView::Lit;
        material_texture_bindings_.clear();
        tracked_texture_resources_.clear();
        active_texture_mips_.clear();
    }

    bool RenderResourceResolver::BuildDefaultPipelineDesc(const asset::ShaderProgramResource &program,
                                                           graphics::PipelineDesc &out_desc,
                                                           const MaterialPipelineState *material_state,
                                                           bool bindless_texture_table_compatible,
                                                           MaterialPass pass, bool cluster_gpu)
    {
        const asset::ShaderProgramVariant variant = pass == MaterialPass::GBufferInstanced
                                                        ? asset::ShaderProgramVariant::Instanced
                                                        : bindless_texture_table_compatible
                                                        ? asset::ShaderProgramVariant::Bindless
                                                        : asset::ShaderProgramVariant::Bound;
        const auto vert_shader = prepared_assets_->Get<asset::ShaderResource>(
            program.GetData(ShaderStage::SHADER_STAGE_VERTEX,
                            ShaderFormat::SHADER_FORMAT_GLSL, variant));
        const auto frag_shader = prepared_assets_->Get<asset::ShaderResource>(
            program.GetData(ShaderStage::SHADER_STAGE_FRAGMENT,
                            ShaderFormat::SHADER_FORMAT_GLSL, variant));
        if (!vert_shader || !frag_shader || !vert_shader->data || !frag_shader->data ||
            vert_shader->status != asset::ShaderStatus::Ready ||
            frag_shader->status != asset::ShaderStatus::Ready)
        {
            return false;
        }

        graphics::PipelineDesc desc{};
        desc.vert_shader = vert_shader->data.get();
        desc.frag_shader = frag_shader->data.get();
        if (pass == MaterialPass::GBuffer || pass == MaterialPass::GBufferInstanced)
        {
            // Deferred G-buffer: canonical 5-attribute layout (matches the
            // data::Vertex field order and the audited tangent convention) into
            // a 6-color MRT + depth. The fourth attachment is the selected
            // object mask, followed by temporal motion and exact handle ID
            // bytes. Handle generations invalidate TAA history globally.
            // Binding 4 stays open for the D5 frame lighting
            // block. Sampler slots 2/5/6/7/8 mirror the StandardPbr material ABI.
            desc.color_attachment_formats = {
                TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM,
                TextureFormat::TEXTURE_FORMAT_RGBA16F,
                TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM,
                TextureFormat::TEXTURE_FORMAT_R8_UNORM,
                TextureFormat::TEXTURE_FORMAT_RGBA16F,
                TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM,
                TextureFormat::TEXTURE_FORMAT_RGBA16F};
            desc.depth_attachment_format = TextureFormat::TEXTURE_FORMAT_D32;
            desc.binding_descs = {{0, sizeof(data::Vertex), false}};
            desc.attri_descs = {
                {0, 0, graphics::VertexFormat::VERTEX_FORMAT_THREE_FLOATS,
                 offsetof(data::Vertex, position)},
                {1, 0, graphics::VertexFormat::VERTEX_FORMAT_THREE_FLOATS,
                 offsetof(data::Vertex, normal)},
                {2, 0, graphics::VertexFormat::VERTEX_FORMAT_TWO_FLOATS,
                 offsetof(data::Vertex, tex_coord)},
                {3, 0, graphics::VertexFormat::VERTEX_FORMAT_THREE_FLOATS,
                 offsetof(data::Vertex, tangent)},
                {4, 0, graphics::VertexFormat::VERTEX_FORMAT_THREE_FLOATS,
                 offsetof(data::Vertex, bitangent)},
            };
            desc.descriptor_binding_descs = {
                {{0, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM_DYNAMIC,
                  ShaderStage::SHADER_STAGE_VERTEX_FRAGMENT},
                 {1, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM_DYNAMIC,
                  ShaderStage::SHADER_STAGE_VERTEX_FRAGMENT},
                 {2, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
                  ShaderStage::SHADER_STAGE_FRAGMENT},
                 {3, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM_DYNAMIC,
                  ShaderStage::SHADER_STAGE_FRAGMENT},
                 {5, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
                  ShaderStage::SHADER_STAGE_FRAGMENT},
                 {6, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
                  ShaderStage::SHADER_STAGE_FRAGMENT},
                 {7, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
                  ShaderStage::SHADER_STAGE_FRAGMENT},
                 {8, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
                  ShaderStage::SHADER_STAGE_FRAGMENT},
                 {9, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM_DYNAMIC,
                  ShaderStage::SHADER_STAGE_FRAGMENT}},
            };
        }
        else
        {
            desc.color_attachment_formats = {TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB};
            desc.depth_attachment_format = TextureFormat::TEXTURE_FORMAT_D32;
            desc.binding_descs = {{0, sizeof(data::Vertex), false}};
            desc.attri_descs = {
                {0, 0, graphics::VertexFormat::VERTEX_FORMAT_THREE_FLOATS,
                 offsetof(data::Vertex, position)},
                {1, 0, graphics::VertexFormat::VERTEX_FORMAT_TWO_FLOATS,
                 offsetof(data::Vertex, tex_coord)},
            };
            desc.descriptor_binding_descs = {
                {{0, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM_DYNAMIC,
                  ShaderStage::SHADER_STAGE_VERTEX},
                 {1, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM_DYNAMIC,
                  ShaderStage::SHADER_STAGE_VERTEX},
                 {3, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_UNIFORM_DYNAMIC,
                  ShaderStage::SHADER_STAGE_FRAGMENT}},
            };
            if (!bindless_texture_table_compatible)
            {
                desc.descriptor_binding_descs[0].insert(
                    desc.descriptor_binding_descs[0].begin() + 2,
                    {2, 1, graphics::DescriptorType::DESCRIPTOR_TYPE_COMBINE_IMAGE_SAMPLER,
                     ShaderStage::SHADER_STAGE_FRAGMENT});
            }
        }
        if(cluster_gpu)
        {
            auto &bindings=desc.descriptor_binding_descs[0];
            std::erase_if(bindings,[](const auto &b){return b.binding==1 || b.binding==9;});
            for(uint32_t b:{10u,11u})bindings.push_back({b,1,graphics::DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER,
                ShaderStage::SHADER_STAGE_VERTEX_FRAGMENT,graphics::StorageBindingAccess::ReadOnly});
        }
        desc.raster_state.front_face = graphics::FrontFace::FRONT_FACE_COUNTER_CLOCKWISE;
        if (material_state)
        {
            desc.raster_state.cull_mode = material_state->double_sided
                                               ? graphics::CullMode::CULL_MODE_NONE
                                               : material_state->cull_mode == MaterialCullMode::Back
                                                     ? graphics::CullMode::CULL_MODE_BACK
                                                     : graphics::CullMode::CULL_MODE_FRONT;
            desc.blend_attachment_state.blend_enabled =
                material_state->blend_mode == MaterialBlendMode::AlphaBlend;
            if (desc.blend_attachment_state.blend_enabled)
            {
                desc.blend_attachment_state.src_color_blend_factor =
                    graphics::BlendFactor::BLEND_FACTOR_SRC_ALPHA;
                desc.blend_attachment_state.dst_color_blend_factor =
                    graphics::BlendFactor::BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            }
        }
        out_desc = std::move(desc);
        return true;
    }

    graphics::TextureSettings RenderResourceResolver::DefaultTextureSettings()
    {
        graphics::TextureSettings settings{};
        settings.mip_levels = 1;
        settings.format = TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB;
        settings.usage = graphics::TextureUsage::TEXTURE_USAGE_TRANSFER_DST |
                         graphics::TextureUsage::TEXTURE_USAGE_SAMPLE;
        return settings;
    }

    graphics::SamplerHandle RenderResourceResolver::GetOrCreateDefaultSampler()
    {
        if (default_sampler_handle_.IsValid())
        {
            return default_sampler_handle_;
        }

        graphics::SamplerSettings settings{};
        settings.max_anisotropy = 16.0f;
        default_sampler_handle_ = backend_->CreateSampler(settings);
        return default_sampler_handle_;
    }

    graphics::SamplerHandle RenderResourceResolver::GetOrCreateSampler(
        const MaterialSamplerDesc &desc)
    {
        const uint64_t key = static_cast<uint64_t>(desc.min_filter) |
                             (static_cast<uint64_t>(desc.mag_filter) << 8) |
                             (static_cast<uint64_t>(desc.address_u) << 16) |
                             (static_cast<uint64_t>(desc.address_v) << 24) |
                             (static_cast<uint64_t>(desc.address_w) << 32);
        const auto existing = material_sampler_cache_.find(key);
        if (existing != material_sampler_cache_.end())
        {
            return existing->second;
        }
        graphics::SamplerSettings settings{};
        settings.min_filter = desc.min_filter == MaterialSamplerFilter::Linear
                                  ? graphics::SamplerFilterType::SAMPLER_FILTER_LINEAR
                                  : graphics::SamplerFilterType::SAMPLER_FILTER_NEAREST;
        settings.mag_filter = desc.mag_filter == MaterialSamplerFilter::Linear
                                  ? graphics::SamplerFilterType::SAMPLER_FILTER_LINEAR
                                  : graphics::SamplerFilterType::SAMPLER_FILTER_NEAREST;
        settings.address_mode_u = desc.address_u == MaterialSamplerAddressMode::Repeat
                                      ? graphics::SamplerAddressMode::SAMPLER_ADDRESS_MODE_REPEAT
                                      : graphics::SamplerAddressMode::SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        settings.address_mode_v = desc.address_v == MaterialSamplerAddressMode::Repeat
                                      ? graphics::SamplerAddressMode::SAMPLER_ADDRESS_MODE_REPEAT
                                      : graphics::SamplerAddressMode::SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        settings.address_mode_w = desc.address_w == MaterialSamplerAddressMode::Repeat
                                      ? graphics::SamplerAddressMode::SAMPLER_ADDRESS_MODE_REPEAT
                                      : graphics::SamplerAddressMode::SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        const graphics::SamplerHandle handle = backend_->CreateSampler(settings);
        if (handle.IsValid())
        {
            material_sampler_cache_.emplace(key, handle);
        }
        return handle;
    }
}
