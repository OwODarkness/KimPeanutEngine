#ifndef KPENGINE_RUNTIME_RENDER_ASSET_PREPARER_H
#define KPENGINE_RUNTIME_RENDER_ASSET_PREPARER_H

#include <memory>
#include <functional>
#include <string>
#include <vector>

#include "asset/asset.h"
#include "asset/common.h"
#include "base/type.h"
#include "render/prepared_render_asset_catalog.h"
#include "resource/environment_ibl_processor.h"

namespace kpengine::runtime
{
    struct RenderPipelineSelectionRequest
    {
        std::string asset_path;
        std::string provenance;
    };

    struct RenderAssetPreparationHooks
    {
        std::function<asset::AssetID(const std::string &)> load_sync;
        std::function<asset::Asset *(asset::AssetID)> get_asset;
        std::function<void(const std::vector<asset::ShaderPtr> &)> process_shaders;
        std::function<std::optional<resource::EnvironmentIblData>(const data::TextureData &)>
            process_environment_ibl;
        std::function<std::size_t()> processed_shader_count;
        std::function<asset::ClusterCacheLoad(const data::MeshData &)> load_cluster_product;
    };

    struct RenderAssetPreparationResult
    {
        std::shared_ptr<const render::PreparedRenderAssetCatalog> catalog;
        std::string diagnostic;

        explicit operator bool() const { return catalog != nullptr; }
    };

    class RenderAssetPreparer final
    {
    public:
        RenderAssetPreparer() = default;
        explicit RenderAssetPreparer(RenderAssetPreparationHooks hooks)
            : hooks_(std::move(hooks))
        {
        }

        RenderAssetPreparationResult Prepare(asset::AssetID level_asset,
                                             GraphicsAPIType api_type,
                                             RenderPipelineSelectionRequest selection = {}) const;
        RenderAssetPreparationResult Prepare(const std::vector<asset::AssetID> &roots,
                                             GraphicsAPIType api_type,
                                             asset::AssetID environment_texture = {},
                                             RenderPipelineSelectionRequest selection = {}) const;

    private:
        RenderAssetPreparationResult Prepare(
            asset::AssetID level_asset, const std::vector<asset::AssetID> &roots,
            asset::AssetID environment_texture, GraphicsAPIType api_type,
            RenderPipelineSelectionRequest selection) const;
        RenderAssetPreparationHooks hooks_;
    };
}

#endif
