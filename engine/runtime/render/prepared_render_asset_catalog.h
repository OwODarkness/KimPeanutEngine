#ifndef KPENGINE_RUNTIME_RENDER_PREPARED_RENDER_ASSET_CATALOG_H
#define KPENGINE_RUNTIME_RENDER_PREPARED_RENDER_ASSET_CATALOG_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

#include "asset/asset.h"
#include "asset/common.h"
#include "base/type.h"
#include "resource/environment_ibl_processor.h"
#include "render/render_profile.h"
#include "data/pipeline_declaration.h"
#include "asset/cluster_geometry_cache.h"

namespace kpengine::runtime
{
    class RenderAssetPreparer;
}

namespace kpengine::asset
{
    struct ShaderProgramResource;
}

namespace kpengine::render
{
    enum class BuiltInRenderAsset : uint8_t
    {
        DeferredLightingProgram,
        ScreenSpaceAoEstimateProgram,
        ScreenSpaceAoFilterProgram,
        GBufferDebugProgram,
        ToneMapProgram,
        TemporalAaProgram,
        HeightFogProgram,
        CaptureViewProgram,
        RayTracingPathTracerProgram,
        DirectionalShadowProgram,
        EditorUiBloomProgram,
        DefaultWhiteTexture,
        DefaultFlatNormalTexture,
        GiComposeProgram,
        HierarchicalDepthProgram,
        ScreenSpaceGiProgram,
        TemporalIrradianceProgram,
        ScreenProbePlaceProgram,
        ScreenProbeTraceProgram,
        ScreenProbeFilterProgram,
        ScreenProbeIntegrateProgram,
        ScreenProbeGatherProgram,
        ScreenProbeMaskProgram,
        ScreenSpaceGiMaskedProgram,
        DeferredGiRayQueryProgram,

        WorldGiTraceProgram,
        WorldGiIrradianceProgram,
        WorldGiDistanceProgram,
        WorldGiQueryProgram,
        WorldGiGatherProgram,
        WorldGiMaskedProgram,
        AreaShadowTraceProgram,
        AreaShadowResolveProgram,
        DeferredGiAreaShadowProgram,
        GeometryTrianglesProgram,
        GeometryClustersProgram,
        ClusterGpuResetProgram,
        ClusterGpuSetupProgram,
        ClusterGpuTraverseProgram,
        ClusterGpuFinalizeProgram,
        ClusterGpuRasterProgram,
        ClusterPbrSourceProgram,
        ClusterGpuClustersProgram,
        ClusterGpuTrianglesProgram,
        ClusterGpuReadbackProgram,
        ComputeFixtureResetProgram,
        ComputeFixtureSetupProgram,
        ComputeFixtureTraverseProgram,
        ComputeFixtureFinalizeProgram,
        ComputeFixtureRasterProgram,
        ShaderLabAoRadiusOne,
        ManyLightsProgram,
        Count,
    };

    struct BuiltInRenderAssetRequirement
    {
        BuiltInRenderAsset role;
        const char *relative_path;
        asset::AssetType expected_type;
    };

    const std::array<BuiltInRenderAssetRequirement,
                     static_cast<size_t>(BuiltInRenderAsset::Count)> &
    GetBuiltInRenderAssetRequirements();

    using PreparedRenderPayload = std::variant<asset::MeshPtr, asset::TexturePtr,
                                               asset::ShaderPtr, asset::ShaderProgramPtr,
                                               asset::MaterialPtr>;

    struct PreparedRenderAssetRecord
    {
        asset::AssetID id;
        PreparedRenderPayload payload;
        std::vector<asset::AssetID> dependencies;
    };

    struct PreparedEnvironmentIbl
    {
        asset::AssetID source_texture;
        resource::EnvironmentIblData data;
    };

    struct PreparedPipelineRecord
    {
        asset::AssetID id;
        std::shared_ptr<const data::PipelineArtifact> artifact;
        std::vector<asset::AssetID> dependencies;
    };

    struct PreparedRenderAssetCatalogBuild
    {
        GraphicsAPIType graphics_api = GraphicsAPIType::GRAPHICS_API_UNKNOW;
        std::vector<PreparedRenderAssetRecord> records;
        std::array<asset::AssetID, static_cast<size_t>(BuiltInRenderAsset::Count)> built_ins{};
        std::vector<PreparedEnvironmentIbl> environment_ibl;
        std::size_t prepared_shader_count = 0;
        RenderProfileTextureMetrics texture_metrics;
        std::vector<PreparedPipelineRecord> pipelines;
        asset::AssetID selected_pipeline;
        std::string pipeline_selection_source;
        std::unordered_map<uint64_t, asset::ClusterCacheLoad> cluster_products;
    };

    class PreparedRenderAssetCatalog final
    {
    public:
        static std::optional<PreparedRenderAssetCatalog> Create(
            PreparedRenderAssetCatalogBuild build, std::string &diagnostic);

        template <typename T>
        std::shared_ptr<const T> Get(asset::AssetID id) const
        {
            const auto record = records_.find(id.Pack());
            if (record == records_.end() || !(record->second.id == id))
            {
                return nullptr;
            }
            const auto *payload = std::get_if<std::shared_ptr<T>>(&record->second.payload);
            return payload != nullptr ? *payload : nullptr;
        }

        template <typename T>
        std::shared_ptr<T> Get(asset::AssetID id)
        {
            const auto record = records_.find(id.Pack());
            if (record == records_.end() || !(record->second.id == id))
            {
                return nullptr;
            }
            auto *payload = std::get_if<std::shared_ptr<T>>(&record->second.payload);
            return payload != nullptr ? *payload : nullptr;
        }

        asset::AssetID GetBuiltIn(BuiltInRenderAsset role) const noexcept;
        std::shared_ptr<const asset::ShaderProgramResource> GetEditorUiBloomProgram() const;
        asset::AssetID ResolveDependency(asset::AssetID owner, size_t index,
                                         asset::AssetType expected_type) const noexcept;
        const PreparedEnvironmentIbl *FindEnvironmentIbl(asset::AssetID source_texture) const;
        std::shared_ptr<const data::PipelineArtifact> GetPipeline(asset::AssetID id) const;
        std::shared_ptr<const asset::ShaderProgramResource> GetPipelineProgram(
            const data::PipelineArtifact &pipeline, std::string_view name) const;
        asset::AssetID GetSelectedPipeline() const noexcept { return selected_pipeline_; }
        const std::string &GetPipelineSelectionSource() const noexcept { return pipeline_selection_source_; }
        std::size_t GetPreparedShaderCount() const noexcept { return prepared_shader_count_; }
        const asset::ClusterCacheLoad *FindClusterProduct(asset::AssetID mesh) const
        { const auto i=cluster_products_.find(mesh.Pack()); return i==cluster_products_.end()?nullptr:&i->second; }
        bool HasClusterProducts() const
        { for(const auto &[id,record]:cluster_products_)if(record.product)return true;return false; }
        const RenderProfileTextureMetrics &GetTextureMetrics() const noexcept
        {
            return texture_metrics_;
        }

    private:
        friend class runtime::RenderAssetPreparer;

        std::unordered_map<uint64_t, PreparedRenderAssetRecord> records_;
        std::array<asset::AssetID, static_cast<size_t>(BuiltInRenderAsset::Count)> built_ins_{};
        std::unordered_map<uint64_t, PreparedEnvironmentIbl> environment_ibl_;
        std::size_t prepared_shader_count_ = 0;
        RenderProfileTextureMetrics texture_metrics_;
        std::unordered_map<uint64_t, PreparedPipelineRecord> pipelines_;
        asset::AssetID selected_pipeline_;
        std::string pipeline_selection_source_;
        std::unordered_map<uint64_t, asset::ClusterCacheLoad> cluster_products_;
    };
}

#endif
