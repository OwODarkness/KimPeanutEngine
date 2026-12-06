#include "render_asset_preparer.h"

#include <algorithm>
#include <filesystem>
#include <unordered_set>
#include <utility>

#include "asset/asset_manager.h"
#include "asset/level.h"
#include "asset/material.h"
#include "asset/mesh.h"
#include "asset/model.h"
#include "asset/shader.h"
#include "asset/shader_program.h"
#include "asset/texture.h"
#include "asset/pipeline.h"
#include "resource/pipeline_processor.h"
#include "config/path.h"
#include "log/logger.h"
#include "resource/resource_pipeline.h"
#include "data/texture_mipmap.h"

namespace kpengine::runtime
{
    namespace
    {
        bool IsTextureDataReady(const data::TextureData &data)
        {
            return data.width != 0 && data.height != 0 && !data.pixels.empty() &&
                   data::IsTextureMipChainValid(data);
        }

        class PreparationTransaction final
        {
        public:
            PreparationTransaction(RenderAssetPreparationHooks hooks, GraphicsAPIType api_type)
                : hooks_(std::move(hooks)), api_type_(api_type)
            {
            }

            RenderAssetPreparationResult Run(asset::AssetID level_asset)
            {
                return Run(level_asset, {}, {}, {});
            }

            RenderAssetPreparationResult Run(
                asset::AssetID level_asset,
                const std::vector<asset::AssetID> &roots,
                asset::AssetID environment_texture, const RenderPipelineSelectionRequest &selection)
            {
                if (api_type_ != GraphicsAPIType::GRAPHICS_API_VULKAN &&
                    api_type_ != GraphicsAPIType::GRAPHICS_API_OPENGL)
                {
                    return Failure("render preparation received an unsupported graphics API");
                }
                if (level_asset.IsValid() && level_asset.type != asset::AssetType::KPAT_Level)
                {
                    return Failure("startup level AssetID is invalid for render preparation");
                }
                if (!level_asset.IsValid() && roots.empty())
                {
                    return Failure("render preparation requires a Level or at least one asset root");
                }
                if (!hooks_.load_sync || !hooks_.get_asset || !hooks_.process_shaders ||
                    !hooks_.process_environment_ibl || !hooks_.processed_shader_count)
                {
                    return Failure("render preparation services are incomplete");
                }
                if (level_asset.IsValid() && !Visit(level_asset))
                {
                    return Failure(diagnostic_);
                }
                if (environment_texture.IsValid() && !Visit(environment_texture))
                {
                    return Failure(diagnostic_);
                }
                for (const asset::AssetID root : roots)
                {
                    if (!Visit(root))
                    {
                        return Failure(diagnostic_);
                    }
                }
                const render::RenderProfileTextureMetrics level_texture_metrics =
                    texture_metrics_;

                render::PreparedRenderAssetCatalogBuild build;
                build.graphics_api = api_type_;
                if (!selection.asset_path.empty())
                {
                    const auto selected = hooks_.load_sync(GetAssetDirectory() + selection.asset_path);
                    if (!selected.IsValid() || selected.type != asset::AssetType::KPAT_RenderPipeline || !Visit(selected))
                        return Failure("selected pipeline failed: " + selection.asset_path + ": " + diagnostic_);
                    const auto payload = hooks_.get_asset(selected)->GetResource<asset::PipelineResource>();
                    if (!payload || payload->document->kind != "root") return Failure("selected pipeline must be a root");
                    build.selected_pipeline = selected;
                    build.pipeline_selection_source = selection.provenance;
                }
                const auto &requirements = render::GetBuiltInRenderAssetRequirements();
                for (size_t index = 0; index < requirements.size(); ++index)
                {
                    const auto &requirement = requirements[index];
                    const asset::AssetID id = hooks_.load_sync(
                        GetAssetDirectory() + requirement.relative_path);
                    if (!id.IsValid() || id.type != requirement.expected_type || !Visit(id))
                    {
                        return Failure("failed to prepare Render built-in '" +
                                       std::string(requirement.relative_path) + "': " + diagnostic_);
                    }
                    build.built_ins[index] = id;
                }

                if (!ProcessShaders())
                {
                    return Failure(diagnostic_);
                }
                build.records = std::move(records_);
                const auto level=level_asset.IsValid()?hooks_.get_asset(level_asset)->GetResource<asset::LevelResource>():nullptr;
                for (const auto &record:build.records)
                {
                    if (record.id.type!=asset::AssetType::KPAT_Mesh) continue;
                    const auto mesh=std::get<asset::MeshPtr>(record.payload);
                    auto result=hooks_.load_cluster_product ? hooks_.load_cluster_product(*mesh->data)
                        : asset::ClusterCacheLoad{{},"cluster product service unavailable"};
                    if (!result.product && level && level->cluster_geometry_required)
                        return Failure("strict cluster product missing: "+result.diagnostic);
                    build.cluster_products.emplace(record.id.Pack(),std::move(result));
                }
                build.pipelines = std::move(pipelines_);
                build.prepared_shader_count = hooks_.processed_shader_count();
                build.texture_metrics = level_texture_metrics;

                if (!PrepareEnvironment(level_asset, environment_texture, build))
                {
                    return Failure(diagnostic_);
                }

                std::string catalog_diagnostic;
                auto catalog = render::PreparedRenderAssetCatalog::Create(
                    std::move(build), catalog_diagnostic);
                if (!catalog)
                {
                    return Failure(catalog_diagnostic);
                }
                return {std::make_shared<const render::PreparedRenderAssetCatalog>(
                            std::move(*catalog)), {}};
            }

        private:
            RenderAssetPreparationResult Failure(std::string diagnostic)
            {
                return {nullptr, std::move(diagnostic)};
            }

            bool Visit(asset::AssetID id)
            {
                if (!id.IsValid())
                {
                    diagnostic_ = "dependency AssetID is invalid";
                    return false;
                }
                if (!visited_.insert(id.Pack()).second)
                {
                    return true;
                }

                asset::Asset *const wrapper = hooks_.get_asset(id);
                if (wrapper == nullptr || !(wrapper->GetID() == id) || !wrapper->IsValid())
                {
                    diagnostic_ = "AssetID " + std::to_string(id.Pack()) +
                                  " is not loaded or has no CPU payload";
                    return false;
                }
                const std::vector<asset::AssetID> dependencies = wrapper->GetDependencies();

                if (id.type == asset::AssetType::KPAT_Level)
                {
                    if (!wrapper->GetResource<asset::LevelResource>())
                    {
                        diagnostic_ = "level AssetID has no LevelResource";
                        return false;
                    }
                }
                else if (id.type == asset::AssetType::KPAT_RenderPipeline)
                {
                    const auto payload = wrapper->GetResource<asset::PipelineResource>();
                    if (!payload || !payload->document || payload->document->dependencies.size() != dependencies.size())
                    {
                        diagnostic_ = "pipeline AssetID has no valid source/dependency payload";
                        return false;
                    }
                    std::vector<data::PipelineDependencyRevision> revisions;
                    size_t index = 0;
                    for (const auto &[name, dependency] : payload->document->dependencies)
                    {
                        const auto dependency_id = dependencies[index++];
                        std::optional<std::string> source_revision;
                        if (dependency.type == "render_pipeline" && payload->bundle)
                        {
                            const auto child = payload->bundle->component_sources.at({payload->bundle->root, name.substr(11)});
                            source_revision = payload->bundle->documents.at(child)->source_revision;
                            const auto wrapper = hooks_.get_asset(dependency_id);
                            const auto child_payload = wrapper ? wrapper->GetResource<asset::PipelineResource>() : nullptr;
                            if (!child_payload || child_payload->document->source_revision != *source_revision)
                            { diagnostic_ = "pipeline dependency source differs from pinned closure: " + child; return false; }
                        }
                        revisions.push_back({name, dependency_id.Pack(), source_revision});
                    }
                    const auto prepared = payload->bundle
                        ? resource::PreparePipelineBundle(payload->bundle, std::move(revisions))
                        : resource::PreparePipelineArtifact(payload->document, std::move(revisions));
                    if (!prepared)
                    {
                        diagnostic_ = prepared.diagnostics.front().pointer + ": " + prepared.diagnostics.front().message;
                        return false;
                    }
                    pipelines_.push_back({id, prepared.artifact, dependencies});
                    for (const auto dependency : dependencies) if (!Visit(dependency)) return false;
                    return true;
                }
                else if (id.type == asset::AssetType::KPAT_Model)
                {
                    const auto model = wrapper->GetResource<asset::ModelResource>();
                    if (!model || !model->GetMesh())
                    {
                        diagnostic_ = "model AssetID has no mesh payload";
                        return false;
                    }
                }
                else if (id.type == asset::AssetType::KPAT_Mesh)
                {
                    const auto payload = wrapper->GetResource<asset::MeshResource>();
                    if (!payload || !payload->data)
                    {
                        diagnostic_ = "mesh AssetID has no MeshData payload";
                        return false;
                    }
                }
                else if (id.type == asset::AssetType::KPAT_Texture)
                {
                    const auto texture = wrapper->GetResource<asset::TextureResource>();
                    if (!texture || !texture->data || !IsTextureDataReady(*texture->data))
                    {
                        diagnostic_ = "texture AssetID has no ready TextureData payload";
                        return false;
                    }
                    ++texture_metrics_.dependency_count;
                    texture_metrics_.decoded_bytes += texture->data->GetTotalByteCount();
                    std::error_code error;
                    const uintmax_t source_bytes =
                        std::filesystem::file_size(wrapper->GetPath(), error);
                    if (!error)
                    {
                        texture_metrics_.source_bytes += source_bytes;
                    }
                }
                else if (id.type != asset::AssetType::KPAT_Shader &&
                         id.type != asset::AssetType::KPAT_ShaderProgram &&
                         id.type != asset::AssetType::KPAT_Material)
                {
                    diagnostic_ = "unsupported render dependency AssetID " +
                                  std::to_string(id.Pack());
                    return false;
                }

                if (id.type != asset::AssetType::KPAT_Level && id.type != asset::AssetType::KPAT_Model)
                {
                    render::PreparedRenderAssetRecord record;
                    record.id = id;
                    record.dependencies = dependencies;
                    switch (id.type)
                    {
                    case asset::AssetType::KPAT_Mesh:
                        record.payload = wrapper->GetResource<asset::MeshResource>();
                        break;
                    case asset::AssetType::KPAT_Texture:
                        record.payload = wrapper->GetResource<asset::TextureResource>();
                        break;
                    case asset::AssetType::KPAT_Shader:
                        record.payload = wrapper->GetResource<asset::ShaderResource>();
                        break;
                    case asset::AssetType::KPAT_ShaderProgram:
                        record.payload = wrapper->GetResource<asset::ShaderProgramResource>();
                        break;
                    case asset::AssetType::KPAT_Material:
                        record.payload = wrapper->GetResource<asset::MaterialResource>();
                        break;
                    default:
                        break;
                    }
                    records_.push_back(std::move(record));
                }

                for (const asset::AssetID dependency : dependencies)
                {
                    if (!Visit(dependency))
                    {
                        return false;
                    }
                }
                return true;
            }

            bool ProcessShaders()
            {
                std::vector<asset::ShaderPtr> shaders;
                std::unordered_set<uint64_t> seen;
                for (const render::PreparedRenderAssetRecord &record : records_)
                {
                    if (record.id.type != asset::AssetType::KPAT_Shader)
                    {
                        continue;
                    }
                    const auto shader = std::get<asset::ShaderPtr>(record.payload);
                    if (shader && seen.insert(record.id.Pack()).second)
                    {
                        shaders.push_back(shader);
                    }
                }
                hooks_.process_shaders(shaders);
                for (const render::PreparedRenderAssetRecord &record : records_)
                {
                    if (record.id.type != asset::AssetType::KPAT_Shader)
                    {
                        continue;
                    }
                    const auto shader = std::get<asset::ShaderPtr>(record.payload);
                    if (!shader || shader->status != asset::ShaderStatus::Ready || !shader->data ||
                        shader->data->api != api_type_ ||
                        (api_type_ == GraphicsAPIType::GRAPHICS_API_VULKAN
                             ? shader->data->byte_code.empty()
                             : shader->data->source.empty()))
                    {
                        diagnostic_ = "shader AssetID " + std::to_string(record.id.Pack()) +
                                      " was not prepared for the selected graphics API";
                        return false;
                    }
                }
                return true;
            }

            bool PrepareEnvironment(asset::AssetID level_asset,
                                    asset::AssetID environment_texture,
                                    render::PreparedRenderAssetCatalogBuild &build)
            {
                asset::AssetID source = environment_texture;
                if (level_asset.IsValid())
                {
                    const asset::LevelResource *const level =
                        hooks_.get_asset(level_asset) != nullptr
                            ? hooks_.get_asset(level_asset)->GetResource<asset::LevelResource>().get()
                            : nullptr;
                    if (level != nullptr && level->environment.has_value())
                    {
                        source = ResolveDependency(level_asset,
                            level->environment->texture.dependency_index,
                            asset::AssetType::KPAT_Texture);
                        if (!source.IsValid())
                        {
                            diagnostic_ = "startup level environment texture dependency is invalid";
                            return false;
                        }
                    }
                }
                if (!source.IsValid()) return true;
                const asset::Asset *const wrapper = hooks_.get_asset(source);
                const auto texture = wrapper != nullptr
                                         ? wrapper->GetResource<asset::TextureResource>()
                                         : nullptr;
                if (!source.IsValid() || !texture || !texture->data ||
                    texture->data->format != TextureFormat::TEXTURE_FORMAT_RGBA16F)
                {
                    diagnostic_ = "startup environment texture is not a valid RGBA16F payload";
                    return false;
                }
                const auto processed = hooks_.process_environment_ibl(*texture->data);
                if (!processed.has_value())
                {
                    diagnostic_ = "startup environment IBL preparation failed";
                    return false;
                }
                build.environment_ibl.push_back({source, *processed});
                return true;
            }

            asset::AssetID ResolveDependency(asset::AssetID owner, size_t index,
                                              asset::AssetType expected_type) const
            {
                const asset::Asset *const wrapper = hooks_.get_asset(owner);
                if (wrapper == nullptr || index >= wrapper->GetDependencies().size())
                {
                    return {};
                }
                const asset::AssetID dependency = wrapper->GetDependencies()[index];
                return dependency.type == expected_type && hooks_.get_asset(dependency) != nullptr
                           ? dependency
                           : asset::AssetID{};
            }

            RenderAssetPreparationHooks hooks_;
            GraphicsAPIType api_type_;
            std::vector<render::PreparedRenderAssetRecord> records_;
            std::vector<render::PreparedPipelineRecord> pipelines_;
            std::unordered_set<uint64_t> visited_;
            std::string diagnostic_;
            render::RenderProfileTextureMetrics texture_metrics_;
        };
    }

    RenderAssetPreparationResult RenderAssetPreparer::Prepare(asset::AssetID level_asset,
                                                               GraphicsAPIType api_type, RenderPipelineSelectionRequest selection) const
    {
        return Prepare(level_asset, {}, {}, api_type, std::move(selection));
    }

    RenderAssetPreparationResult RenderAssetPreparer::Prepare(
        const std::vector<asset::AssetID> &roots, GraphicsAPIType api_type,
        const asset::AssetID environment_texture, RenderPipelineSelectionRequest selection) const
    {
        return Prepare({}, roots, environment_texture, api_type, std::move(selection));
    }

    RenderAssetPreparationResult RenderAssetPreparer::Prepare(
        asset::AssetID level_asset, const std::vector<asset::AssetID> &roots,
        const asset::AssetID environment_texture, GraphicsAPIType api_type, RenderPipelineSelectionRequest selection) const
    {
        try
        {
            RenderAssetPreparationHooks hooks = hooks_;
            resource::ResourcePipeline pipeline;
            if (!hooks.load_sync || !hooks.get_asset || !hooks.process_shaders ||
                !hooks.process_environment_ibl || !hooks.processed_shader_count)
            {
                resource::ResourcePipelineContext context{};
                context.graphics_type = api_type;
                pipeline.Initialize(context);
                asset::AssetManager &assets = asset::AssetManager::GetInstance();
                hooks.load_sync = [&assets](const std::string &path) { return assets.LoadSync(path); };
                hooks.get_asset = [&assets](asset::AssetID id) { return assets.GetAsset(id); };
                hooks.process_shaders = [&pipeline](const std::vector<asset::ShaderPtr> &shaders)
                { pipeline.ProcessShader(shaders); };
                hooks.process_environment_ibl = [&pipeline](const data::TextureData &source)
                { return pipeline.ProcessEnvironmentIbl(source); };
                hooks.processed_shader_count = [&pipeline]()
                { return pipeline.GetProcessedShaderCount(); };
            }
            if (!hooks.load_cluster_product)
                hooks.load_cluster_product=[](const data::MeshData &mesh) {
                    return asset::LoadClusterMeshCached(mesh,project_root/"save/cluster_geometry");
                };
            PreparationTransaction transaction(std::move(hooks), api_type);
            return transaction.Run(level_asset, roots, environment_texture, selection);
        }
        catch (const std::exception &error)
        {
            return {nullptr, std::string("render asset preparation threw: ") + error.what()};
        }
        catch (...)
        {
            return {nullptr, "render asset preparation threw an unknown exception"};
        }
    }
}
