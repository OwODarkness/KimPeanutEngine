#ifndef KPENGINE_RUNTIME_RENDER_RENDER_RESOURCE_RESOLVER_H
#define KPENGINE_RUNTIME_RENDER_RENDER_RESOURCE_RESOLVER_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

#include "asset/common.h"
#include "graphics/backend/common/api.h"
#include "graphics/backend/common/bindless_texture.h"
#include "graphics/backend/common/pipeline_types.h"
#include "graphics/backend/common/texture.h"
#include "data/mesh.h"
#include "pipeline_cache_key.h"
#include "render/material/material_system.h"
#include "prepared_render_asset_catalog.h"
#include "render_resource.h"
#include "render_profile.h"
#include "geometry_diagnostic_view.h"
#include "cluster_geometry/cluster_residency.h"
#include "cluster_geometry/cluster_gpu_selection.h"

namespace kpengine::asset
{
    struct ShaderProgramResource;
    struct TextureResource;
}

namespace kpengine::data
{
    struct TextureData;
}

namespace kpengine::graphics
{
    class RenderBackend;
}

namespace kpengine::render
{
    enum class TextureCacheVariant : uint8_t
    {
        Source,
        EnvironmentIrradiance,
        EnvironmentPrefilter,
        EnvironmentBrdfLut,
    };

    // Texture identity includes source asset generation, resolved GPU format,
    // and a Render-private derived-artifact variant. This separates sRGB,
    // linear UNORM, HDR, and environment-derived interpretations without
    // folding policy bits into AssetID generation bits.
    struct TextureCacheKey
    {
        asset::AssetID asset_id{};
        TextureFormat format = TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB;
        TextureCacheVariant variant = TextureCacheVariant::Source;
        uint32_t first_resident_mip = 0;

        bool operator==(const TextureCacheKey &other) const noexcept
        {
            return asset_id == other.asset_id && format == other.format &&
                   variant == other.variant && first_resident_mip == other.first_resident_mip;
        }
    };

    struct TextureCacheKeyHash
    {
        std::size_t operator()(const TextureCacheKey &key) const noexcept
        {
            const std::size_t asset_hash = std::hash<uint64_t>{}(key.asset_id.Pack());
            const std::size_t format_hash = std::hash<uint8_t>{}(
                static_cast<uint8_t>(key.format));
            const std::size_t variant_hash = std::hash<uint8_t>{}(
                static_cast<uint8_t>(key.variant));
            const std::size_t mip_hash = std::hash<uint32_t>{}(key.first_resident_mip);
            return asset_hash ^ (format_hash << 1) ^ (variant_hash << 3) ^ (mip_hash << 5);
        }
    };

    // Render-private owner for resolved static RHI resources. It accepts only
    // render policy and asset-backed CPU data; it never exposes backend-native
    // objects or lets callers access the backend directly.
    class RenderResourceResolver final : public IMaterialResourceResolver
    {
    public:
        struct ResolvedMaterialTextureBindings
        {
            std::unordered_map<uint32_t, TextureBinding> textures;
            std::unordered_map<uint32_t, graphics::BindlessTextureHandle> bindless_slots;
            // RT consumes the global texture table even when a raster material
            // uses ordinary descriptors and its template is not bindless-ready.
            std::unordered_map<uint32_t, graphics::BindlessTextureHandle>
                ray_tracing_bindless_slots;
            bool uses_bindless_textures = false;
        };
        RenderResourceResolver(graphics::RenderBackend &backend,
                               const PreparedRenderAssetCatalog &prepared_assets);

        graphics::PipelineHandle GetOrCreateDefaultPipeline(
            asset::AssetID program_id, const asset::ShaderProgramResource &program,
            const MaterialPipelineState *material_state = nullptr,
            bool bindless_texture_table_compatible = false,
            MaterialPass pass = MaterialPass::Scene);
        graphics::MeshHandle GetOrCreateMesh(asset::AssetID asset_id,
                                             const data::MeshData &data);
        graphics::PipelineHandle GetOrCreateComputePipeline(asset::AssetID program_id,
                                                            const graphics::ComputePipelineDesc &desc);
        uint32_t GetMeshTriangleCount(graphics::MeshHandle mesh) const;
        uint32_t MaxIndirectDrawCount() const {return backend_->GetCapabilities().max_draw_indirect_count;}
        graphics::PipelineHandle FindClusterGpuPipeline(MaterialTemplateHandle) const;
        // Render owns this API-neutral copy of the imported section ranges.
        // Callers use it to issue one indexed draw per section without
        // reaching into backend mesh resources.
        const std::vector<data::MeshSection> *FindMeshSections(
            graphics::MeshHandle mesh) const;
        TextureBinding GetOrCreateTextureBinding(
            asset::AssetID asset_id, const data::TextureData &data,
            MaterialTextureColorSpace color_space = MaterialTextureColorSpace::Srgb,
            const MaterialSamplerDesc *sampler_desc = nullptr,
            TextureCacheVariant variant = TextureCacheVariant::Source);
        GeometryDiagnosticView SetGeometryDiagnosticView(GeometryDiagnosticView view);
        MaterialResolution ResolveTemplate(MaterialTemplateHandle handle,
                                           const MaterialTemplateDesc &desc) override;
        MaterialResolution ResolveInstance(MaterialInstanceHandle handle,
            const MaterialTemplateDesc &desc,
            const std::vector<MaterialParameterValue> &effective_values) override;
        void ReleaseTemplate(MaterialTemplateHandle handle) override;
        void ReleaseInstance(MaterialInstanceHandle handle) override;
        graphics::PipelineHandle FindMaterialPipeline(MaterialTemplateHandle handle,
                                                      MaterialPass pass) const;
        const ResolvedMaterialTextureBindings *FindTextureBindings(
            MaterialInstanceHandle handle) const;
        bool UsesBindlessTextures(MaterialInstanceHandle handle) const;
        RenderProfileTextureMetrics GetTextureMetrics() const;
        bool PollTextureResidency();
        // Counts the retire window down and reports whether any texture is now
        // ready to destroy. Split from the destroy so the caller can drop the
        // descriptor sets that reference an image view before it goes away: a
        // view must not be destroyed while any set still holds it.
        bool TickRetiredTextures();
        // Destroys every texture whose retire window has elapsed. Returns true
        // when at least one was destroyed.
        bool DestroyRetiredTextures();
        void Cleanup();
        ClusterResidency &Clusters() {return clusters_;}
        const ClusterResidency &Clusters() const {return clusters_;}
        ClusterGpuSelection &GpuClusters() {return gpu_clusters_;}
        const ClusterGpuSelection &GpuClusters() const {return gpu_clusters_;}
        ClusterReferenceSettings cluster_settings;

    private:
        bool BuildDefaultPipelineDesc(const asset::ShaderProgramResource &program,
                                             graphics::PipelineDesc &out_desc,
                                             const MaterialPipelineState *material_state,
                                             bool bindless_texture_table_compatible,
                                             MaterialPass pass, bool cluster_gpu=false);
        static graphics::TextureSettings DefaultTextureSettings();
        graphics::SamplerHandle GetOrCreateDefaultSampler();
        graphics::SamplerHandle GetOrCreateSampler(const MaterialSamplerDesc &desc);

        ClusterResidency clusters_;
        ClusterGpuSelection gpu_clusters_;
        graphics::RenderBackend *backend_ = nullptr;
        const PreparedRenderAssetCatalog *prepared_assets_ = nullptr;
        std::unordered_map<PipelineCacheKey, graphics::PipelineHandle, PipelineCacheKeyHash>
            pipeline_cache_;
        std::unordered_map<uint64_t, graphics::MeshHandle> mesh_cache_;
        std::unordered_map<graphics::MeshHandle, uint32_t> mesh_triangle_counts_;
        std::unordered_map<graphics::MeshHandle, std::vector<data::MeshSection>>
            mesh_sections_;
        std::unordered_map<TextureCacheKey, graphics::TextureHandle, TextureCacheKeyHash>
            texture_cache_;
        std::unordered_map<TextureCacheKey, uint64_t, TextureCacheKeyHash>
            texture_cache_bytes_;
        std::unordered_map<uint64_t, graphics::SamplerHandle> material_sampler_cache_;
        std::unordered_map<MaterialTemplateHandle,
                           std::unordered_map<MaterialPass, graphics::PipelineHandle>>
            material_pipelines_;
        std::unordered_map<MaterialTemplateHandle,
                           std::unordered_map<MaterialPass, graphics::PipelineHandle>>
            triangle_pipelines_;
        std::unordered_map<MaterialTemplateHandle,
                           std::unordered_map<MaterialPass, graphics::PipelineHandle>>
            cluster_pipelines_;
        std::unordered_map<MaterialTemplateHandle,std::array<graphics::PipelineHandle,3>> cluster_gpu_pipelines_;
        GeometryDiagnosticView geometry_diagnostic_view_ = GeometryDiagnosticView::Lit;
        std::unordered_map<MaterialInstanceHandle, ResolvedMaterialTextureBindings>
            material_texture_bindings_;
        std::unordered_map<uint64_t, std::weak_ptr<const asset::TextureResource>>
            tracked_texture_resources_;
        std::unordered_map<uint64_t, uint32_t> active_texture_mips_;
        struct RetiredTexture
        {
            graphics::TextureHandle handle;
            uint64_t bytes = 0;
            uint32_t frames_remaining = 0;
            // The retire runs in two windows. The first lets the frame slots
            // drop the descriptor sets that captured this texture's view; the
            // second lets every slot actually reach its own drop point, which
            // only happens after that slot's submission fence is waited. Only
            // then may the view go away.
            bool bindings_invalidated = false;
        };
        std::vector<RetiredTexture> retired_textures_;
        graphics::SamplerHandle default_sampler_handle_;
        uint64_t resident_texture_bytes_ = 0;
    };
}

#endif
