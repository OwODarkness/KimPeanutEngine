#include "prepared_render_asset_catalog.h"

#include "data/texture_mipmap.h"

#include <algorithm>
#include <type_traits>

#include "asset/shader.h"
#include "asset/shader_program.h"

namespace kpengine::render
{
    namespace
    {
        constexpr std::array<BuiltInRenderAssetRequirement,
                             static_cast<size_t>(BuiltInRenderAsset::Count)>
            kBuiltInRequirements{{
                {BuiltInRenderAsset::DeferredLightingProgram, "shader/deferred_lighting.shader",
                 asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ScreenSpaceAoEstimateProgram,
                 "shader/screen_space_ao_estimate.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ScreenSpaceAoFilterProgram,
                 "shader/screen_space_ao_filter.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::GBufferDebugProgram, "shader/gbuffer_debug_view.shader",
                 asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ToneMapProgram, "shader/tone_map.shader",
                 asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::TemporalAaProgram, "shader/temporal_aa.shader",
                 asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::HeightFogProgram, "shader/height_fog.shader",
                 asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::CaptureViewProgram, "shader/capture_view.shader",
                 asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::RayTracingPathTracerProgram,
                 "shader/ray_tracing_path_tracer.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::DirectionalShadowProgram,
                 "shader/directional_shadow_depth.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::EditorUiBloomProgram, "shader/editor_ui_bloom.shader",
                 asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::DefaultWhiteTexture, "texture/default/default_white.png",
                 asset::AssetType::KPAT_Texture},
                {BuiltInRenderAsset::DefaultFlatNormalTexture,
                 "texture/default/default_flat_normal.png", asset::AssetType::KPAT_Texture},
                {BuiltInRenderAsset::GiComposeProgram, "shader/gi_compose.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::HierarchicalDepthProgram, "shader/hierarchical_depth.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ScreenSpaceGiProgram, "shader/screen_space_gi.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::TemporalIrradianceProgram, "shader/temporal_irradiance.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ScreenProbePlaceProgram, "shader/screen_probe_place.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ScreenProbeTraceProgram, "shader/screen_probe_trace.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ScreenProbeFilterProgram, "shader/screen_probe_filter.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ScreenProbeIntegrateProgram, "shader/screen_probe_integrate.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ScreenProbeGatherProgram, "shader/screen_probe_gather.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ScreenProbeMaskProgram, "shader/screen_probe_mask.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ScreenSpaceGiMaskedProgram, "shader/screen_space_gi_masked.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::DeferredGiRayQueryProgram, "shader/deferred_gi_ray_query.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::WorldGiTraceProgram, "shader/world_gi_trace.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::WorldGiIrradianceProgram, "shader/world_gi_irradiance.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::WorldGiDistanceProgram, "shader/world_gi_distance.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::WorldGiQueryProgram, "shader/world_gi_query.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::WorldGiGatherProgram, "shader/world_gi_gather.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::WorldGiMaskedProgram, "shader/world_gi_masked.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::AreaShadowTraceProgram, "shader/area_shadow_trace.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::AreaShadowResolveProgram, "shader/area_shadow_resolve.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::DeferredGiAreaShadowProgram, "shader/deferred_gi_area_shadow.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::GeometryTrianglesProgram, "shader/geometry_triangles.shader",
                 asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::GeometryClustersProgram, "shader/geometry_clusters.shader",
                 asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ClusterGpuResetProgram,"shader/cg4_reset.shader",asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ClusterGpuSetupProgram,"shader/cg4_setup.shader",asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ClusterGpuTraverseProgram,"shader/cg4_traverse.shader",asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ClusterGpuFinalizeProgram,"shader/cg4_finalize.shader",asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ClusterGpuRasterProgram,"shader/cg4_raster.shader",asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ClusterPbrSourceProgram,"shader/pbr_gbuffer.shader",asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ClusterGpuClustersProgram,"shader/cg4_clusters.shader",asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ClusterGpuTrianglesProgram,"shader/cg4_triangles.shader",asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ClusterGpuReadbackProgram,"shader/cg4_readback.shader",asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ComputeFixtureResetProgram, "shader/cg2_reset.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ComputeFixtureSetupProgram, "shader/cg2_setup.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ComputeFixtureTraverseProgram, "shader/cg2_traverse.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ComputeFixtureFinalizeProgram, "shader/cg2_finalize.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ComputeFixtureRasterProgram, "shader/cg2_raster.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ShaderLabAoRadiusOne, "shader/shader_lab_ao.shader", asset::AssetType::KPAT_ShaderProgram},
                {BuiltInRenderAsset::ManyLightsProgram, "shader/many_lights.shader", asset::AssetType::KPAT_ShaderProgram},
            }};

        static_assert([] {
            for (size_t index = 0; index < kBuiltInRequirements.size(); ++index)
                if (static_cast<size_t>(kBuiltInRequirements[index].role) != index) return false;
            return true;
        }(), "Built-in Render asset roles must follow their enum order");

        bool PayloadMatchesType(const PreparedRenderPayload &payload, asset::AssetType type)
        {
            return std::visit(
                [type](const auto &ptr)
                {
                    using Pointer = std::decay_t<decltype(ptr)>;
                    if (ptr == nullptr)
                    {
                        return false;
                    }
                    if constexpr (std::is_same_v<Pointer, asset::MeshPtr>)
                    {
                        return type == asset::AssetType::KPAT_Mesh;
                    }
                    if constexpr (std::is_same_v<Pointer, asset::TexturePtr>)
                    {
                        return type == asset::AssetType::KPAT_Texture;
                    }
                    if constexpr (std::is_same_v<Pointer, asset::ShaderPtr>)
                    {
                        return type == asset::AssetType::KPAT_Shader;
                    }
                    if constexpr (std::is_same_v<Pointer, asset::ShaderProgramPtr>)
                    {
                        return type == asset::AssetType::KPAT_ShaderProgram;
                    }
                    if constexpr (std::is_same_v<Pointer, asset::MaterialPtr>)
                    {
                        return type == asset::AssetType::KPAT_Material;
                    }
                    return false;
                },
                payload);
        }

        bool IsTextureDataReady(const data::TextureData &data)
        {
            return data.width != 0 && data.height != 0 && !data.pixels.empty() &&
                   data::IsTextureMipChainValid(data);
        }

        bool IsSupportedGraphicsApi(GraphicsAPIType api)
        {
            return api == GraphicsAPIType::GRAPHICS_API_WEBGL2 ||
                   api == GraphicsAPIType::GRAPHICS_API_VULKAN ||
                   api == GraphicsAPIType::GRAPHICS_API_OPENGL;
        }

        bool IsShaderArtifactReady(const asset::ShaderResource &shader,
                                   GraphicsAPIType api)
        {
            if (shader.status != asset::ShaderStatus::Ready || !shader.data ||
                shader.data->api != api || shader.desc.stage == ShaderStage::SHADER_STAGE_UNKNOW ||
                shader.data->stage != shader.desc.stage)
            {
                return false;
            }
            if (api == GraphicsAPIType::GRAPHICS_API_WEBGL2)
                return shader.data->IsWebGL2Source();
            return api == GraphicsAPIType::GRAPHICS_API_VULKAN
                       ? !shader.data->byte_code.empty()
                       : !shader.data->source.empty();
        }

        bool ValidateProgram(const PreparedRenderAssetRecord &record,
                             const std::unordered_map<uint64_t, PreparedRenderAssetRecord> &records,
                             std::string &diagnostic)
        {
            const auto *program = std::get_if<asset::ShaderProgramPtr>(&record.payload);
            if (program == nullptr || *program == nullptr)
            {
                return false;
            }

            const bool is_ray_tracing_program =
                (*program)->GetData(ShaderStage::SHADER_STAGE_RAYGEN,
                                    ShaderFormat::SHADER_FORMAT_GLSL,
                                    asset::ShaderProgramVariant::Bound)
                    .IsValid();
            const bool is_compute_program = (*program)->GetData(ShaderStage::SHADER_STAGE_COMPUTE,
                ShaderFormat::SHADER_FORMAT_GLSL, asset::ShaderProgramVariant::Bound).IsValid();
            constexpr std::array other_stages{ShaderStage::SHADER_STAGE_VERTEX, ShaderStage::SHADER_STAGE_FRAGMENT,
                ShaderStage::SHADER_STAGE_GEOMETRY, ShaderStage::SHADER_STAGE_RAYGEN, ShaderStage::SHADER_STAGE_MISS,
                ShaderStage::SHADER_STAGE_VISIBILITY_MISS, ShaderStage::SHADER_STAGE_CLOSEST_HIT};
            if (is_compute_program && std::any_of(other_stages.begin(), other_stages.end(), [&](ShaderStage stage) {
                return (*program)->GetData(stage, ShaderFormat::SHADER_FORMAT_GLSL).IsValid();
            }))
            {
                diagnostic = "prepared compute program cannot mix graphics or ray-tracing stages";
                return false;
            }
            const std::vector<ShaderStage> required_stages =
                is_compute_program ? std::vector<ShaderStage>{ShaderStage::SHADER_STAGE_COMPUTE} : is_ray_tracing_program
                    ? std::vector<ShaderStage>{ShaderStage::SHADER_STAGE_RAYGEN,
                                               ShaderStage::SHADER_STAGE_MISS,
                                               ShaderStage::SHADER_STAGE_VISIBILITY_MISS,
                                               ShaderStage::SHADER_STAGE_CLOSEST_HIT}
                    : std::vector<ShaderStage>{ShaderStage::SHADER_STAGE_VERTEX,
                                               ShaderStage::SHADER_STAGE_FRAGMENT};

            for (const ShaderStage stage : required_stages)
            {
                const asset::AssetID shader_id = (*program)->GetData(
                    stage, ShaderFormat::SHADER_FORMAT_GLSL,
                    asset::ShaderProgramVariant::Bound);
                if (stage == ShaderStage::SHADER_STAGE_VISIBILITY_MISS &&
                    !shader_id.IsValid())
                {
                    continue;
                }
                const auto shader_record = records.find(shader_id.Pack());
                const auto stage_name = [](ShaderStage value) {
                    switch (value)
                    {
                    case ShaderStage::SHADER_STAGE_RAYGEN:
                        return "raygen";
                    case ShaderStage::SHADER_STAGE_MISS:
                        return "miss";
                    case ShaderStage::SHADER_STAGE_VISIBILITY_MISS:
                        return "visibility_miss";
                    case ShaderStage::SHADER_STAGE_CLOSEST_HIT:
                        return "closest_hit";
                    case ShaderStage::SHADER_STAGE_VERTEX:
                        return "vertex";
                    case ShaderStage::SHADER_STAGE_COMPUTE:
                        return "compute";
                    case ShaderStage::SHADER_STAGE_FRAGMENT:
                        return "fragment";
                    default:
                        return "unknown";
                    }
                };
                if (!shader_id.IsValid() || shader_id.type != asset::AssetType::KPAT_Shader ||
                    shader_record == records.end() || !(shader_record->second.id == shader_id))
                {
                    diagnostic = "prepared shader program AssetID " +
                                 std::to_string(record.id.Pack()) +
                                 " has an unbound or unlisted required stage '" +
                                 stage_name(stage) + "' (shader " +
                                 std::to_string(shader_id.Pack()) + ")";
                    return false;
                }

                const auto shader = std::get_if<asset::ShaderPtr>(&shader_record->second.payload);
                if (shader == nullptr || *shader == nullptr || (*shader)->format != ShaderFormat::SHADER_FORMAT_GLSL ||
                    (*shader)->variant != asset::ShaderProgramVariant::Bound ||
                    (*shader)->desc.stage != stage || (*shader)->data == nullptr ||
                    (*shader)->data->stage != stage)
                {
                    diagnostic = "prepared shader program AssetID " +
                                 std::to_string(record.id.Pack()) +
                                 " has a stage binding that disagrees with its dependency";
                    return false;
                }
            }
            return true;
        }
    }

    const std::array<BuiltInRenderAssetRequirement,
                     static_cast<size_t>(BuiltInRenderAsset::Count)> &
    GetBuiltInRenderAssetRequirements()
    {
        return kBuiltInRequirements;
    }

    std::optional<PreparedRenderAssetCatalog> PreparedRenderAssetCatalog::Create(
        PreparedRenderAssetCatalogBuild build, std::string &diagnostic)
    {
        if (!IsSupportedGraphicsApi(build.graphics_api))
        {
            diagnostic = "prepared render catalog has no supported graphics API";
            return std::nullopt;
        }

        PreparedRenderAssetCatalog catalog;
        catalog.prepared_shader_count_ = build.prepared_shader_count;
        catalog.texture_metrics_ = build.texture_metrics;

        for (auto &record : build.records)
        {
            if (!record.id.IsValid() || !PayloadMatchesType(record.payload, record.id.type))
            {
                diagnostic = "prepared render catalog contains an invalid payload for AssetID " +
                             std::to_string(record.id.Pack());
                return std::nullopt;
            }
            if (!catalog.records_.emplace(record.id.Pack(), std::move(record)).second)
            {
                diagnostic = "prepared render catalog contains a duplicate AssetID";
                return std::nullopt;
            }
        }

        for (auto &pipeline : build.pipelines)
        {
            if (!pipeline.id.IsValid() || pipeline.id.type != asset::AssetType::KPAT_RenderPipeline ||
                !pipeline.artifact || !pipeline.artifact->document || pipeline.artifact->definition_hash.empty() ||
                pipeline.dependencies.size() != pipeline.artifact->dependencies.size())
            {
                diagnostic = "prepared pipeline has invalid identity, artifact or dependencies";
                return std::nullopt;
            }
            auto declaration = pipeline.artifact->document->dependencies.begin();
            if (pipeline.dependencies.size() != pipeline.artifact->document->dependencies.size())
            {
                diagnostic = "prepared pipeline dependency declarations do not match its artifact";
                return std::nullopt;
            }
            for (size_t i = 0; i < pipeline.dependencies.size(); ++i, ++declaration)
            {
                const auto &dependency = pipeline.dependencies[i];
                const auto found = catalog.records_.find(dependency.Pack());
                const bool pipeline_dependency = dependency.type == asset::AssetType::KPAT_RenderPipeline &&
                    std::any_of(build.pipelines.begin(), build.pipelines.end(), [&](const auto &entry) { return entry.id == dependency; });
                if ((!pipeline_dependency && (found == catalog.records_.end() || found->second.id != dependency)) ||
                    pipeline.artifact->dependencies[i].asset_identity != dependency.Pack() ||
                    pipeline.artifact->dependencies[i].name != declaration->first ||
                    dependency.type != (declaration->second.type == "render_pipeline" ? asset::AssetType::KPAT_RenderPipeline : declaration->second.type == "shader_program" ? asset::AssetType::KPAT_ShaderProgram : asset::AssetType::KPAT_Material))
                {
                    diagnostic = "prepared pipeline references a missing or mismatched dependency";
                    return std::nullopt;
                }
            }
            if (!catalog.pipelines_.emplace(pipeline.id.Pack(), std::move(pipeline)).second)
            {
                diagnostic = "prepared pipeline contains a duplicate AssetID";
                return std::nullopt;
            }
        }

        if (build.selected_pipeline.IsValid() && !catalog.GetPipeline(build.selected_pipeline))
        { diagnostic = "selected pipeline is not prepared"; return std::nullopt; }
        catalog.selected_pipeline_ = build.selected_pipeline;
        for (const auto &[key, record] : build.cluster_products)
        {
            const auto mesh=catalog.records_.find(key);
            if (mesh==catalog.records_.end() || mesh->second.id.type!=asset::AssetType::KPAT_Mesh)
            { diagnostic="cluster product has no prepared source mesh"; return std::nullopt; }
            if (record.product && (!record.serialized || record.product->dependency_hash!=resource::ClusterDependencyHash()))
            { diagnostic="cluster product is missing its validated upload artifact/revision"; return std::nullopt; }
        }
        catalog.cluster_products_=std::move(build.cluster_products);
        catalog.pipeline_selection_source_ = std::move(build.pipeline_selection_source);

        for (const auto &[packed_id, record] : catalog.records_)
        {
            (void)packed_id;
            if (record.id.type == asset::AssetType::KPAT_Shader)
            {
                const auto *shader = std::get_if<asset::ShaderPtr>(&record.payload);
                if (shader == nullptr || *shader == nullptr ||
                    !IsShaderArtifactReady(**shader, build.graphics_api))
                {
                    diagnostic = "prepared shader AssetID " + std::to_string(record.id.Pack()) +
                                 " is not ready for the selected graphics API";
                    return std::nullopt;
                }
            }
            for (const asset::AssetID dependency : record.dependencies)
            {
                const auto dependency_record = catalog.records_.find(dependency.Pack());
                if (!dependency.IsValid() || dependency_record == catalog.records_.end() ||
                    !(dependency_record->second.id == dependency))
                {
                    diagnostic = "prepared render catalog has an unresolved dependency for AssetID " +
                                 std::to_string(record.id.Pack());
                    return std::nullopt;
                }
            }
        }

        for (const auto &[packed_id, record] : catalog.records_)
        {
            (void)packed_id;
            if (record.id.type == asset::AssetType::KPAT_ShaderProgram &&
                !ValidateProgram(record, catalog.records_, diagnostic))
            {
                if (diagnostic.empty())
                {
                    diagnostic = "prepared shader program has an invalid payload";
                }
                return std::nullopt;
            }
        }

        for (size_t index = 0; index < build.built_ins.size(); ++index)
        {
            const asset::AssetID id = build.built_ins[index];
            const auto &requirement = kBuiltInRequirements[index];
            if (requirement.role != static_cast<BuiltInRenderAsset>(index))
            {
                diagnostic = "built-in Render asset role table is not ordinally aligned";
                return std::nullopt;
            }
            const auto record = catalog.records_.find(id.Pack());
            if (!id.IsValid() || id.type != requirement.expected_type ||
                record == catalog.records_.end() || !(record->second.id == id))
            {
                diagnostic = "prepared render catalog is missing built-in role " +
                             std::to_string(index);
                return std::nullopt;
            }
            catalog.built_ins_[index] = id;
        }

        for (auto &environment : build.environment_ibl)
        {
            const auto source = catalog.records_.find(environment.source_texture.Pack());
            if (!environment.source_texture.IsValid() ||
                environment.source_texture.type != asset::AssetType::KPAT_Texture ||
                source == catalog.records_.end() ||
                !std::holds_alternative<asset::TexturePtr>(source->second.payload) ||
                !IsTextureDataReady(environment.data.irradiance) ||
                !IsTextureDataReady(environment.data.prefiltered_radiance) ||
                !IsTextureDataReady(environment.data.brdf_lut) ||
                environment.data.prefilter_level_count == 0 ||
                !catalog.environment_ibl_.emplace(environment.source_texture.Pack(),
                                                  std::move(environment)).second)
            {
                diagnostic = "prepared render catalog contains invalid environment IBL data";
                return std::nullopt;
            }
        }
        diagnostic.clear();
        return catalog;
    }

    std::shared_ptr<const data::PipelineArtifact> PreparedRenderAssetCatalog::GetPipeline(asset::AssetID id) const
    {
        const auto found = pipelines_.find(id.Pack());
        return found != pipelines_.end() && found->second.id == id ? found->second.artifact : nullptr;
    }

    std::shared_ptr<const asset::ShaderProgramResource>
    PreparedRenderAssetCatalog::GetPipelineProgram(
        const data::PipelineArtifact &pipeline, std::string_view name) const
    {
        for (const auto &dependency : pipeline.dependencies)
        {
            if (dependency.name == name)
                return Get<asset::ShaderProgramResource>(asset::AssetID::Unpack(dependency.asset_identity));
        }
        return nullptr;
    }

    asset::AssetID PreparedRenderAssetCatalog::GetBuiltIn(BuiltInRenderAsset role) const noexcept
    {
        const size_t index = static_cast<size_t>(role);
        return index < built_ins_.size() ? built_ins_[index] : asset::AssetID{};
    }

    std::shared_ptr<const asset::ShaderProgramResource>
    PreparedRenderAssetCatalog::GetEditorUiBloomProgram() const
    {
        return Get<asset::ShaderProgramResource>(
            GetBuiltIn(BuiltInRenderAsset::EditorUiBloomProgram));
    }

    asset::AssetID PreparedRenderAssetCatalog::ResolveDependency(
        asset::AssetID owner, size_t index, asset::AssetType expected_type) const noexcept
    {
        const auto record = records_.find(owner.Pack());
        if (record == records_.end() || !(record->second.id == owner) ||
            index >= record->second.dependencies.size())
        {
            return {};
        }
        const asset::AssetID dependency = record->second.dependencies[index];
        return dependency.type == expected_type && records_.find(dependency.Pack()) != records_.end()
                   ? dependency
                   : asset::AssetID{};
    }

    const PreparedEnvironmentIbl *PreparedRenderAssetCatalog::FindEnvironmentIbl(
        asset::AssetID source_texture) const
    {
        const auto found = environment_ibl_.find(source_texture.Pack());
        return found == environment_ibl_.end() ? nullptr : &found->second;
    }
}
