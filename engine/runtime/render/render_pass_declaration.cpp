#include "render_pass_declaration.h"
#include "render_graph/pipeline_compiler.h"
#include "renderer_frame_targets.h"
#include "passes/temporal_aa_pass.h"
#include "passes/temporal_irradiance_pass.h"
#include "passes/tone_map_pipeline_contract.h"
#include "render_world/scene_draw_list.h"
#include "gi/hierarchical_depth.h"
#include "passes/screen_probe_gather_pass.h"
#include "passes/world_irradiance_pass.h"
#include "passes/area_shadow_pass.h"
#include "passes/water_tank_pass.h"

#include <algorithm>
#include <stdexcept>
#include <tuple>

namespace kpengine::render
{
    namespace
    {
        using Role = RenderFrameResourceRole;
        using Kind = data::PipelineResourceKind;
        using Usage = RenderGraphUsage;
        using Stage = RenderGraphStage;
        using Scope = RenderGraphAttachmentScope;
        struct Provider { const char *name; Role role; };
        constexpr Provider kProviders[]{
            {"cluster.queue_a",Role::ClusterQueueA},
            {"cluster.queue_b",Role::ClusterQueueB},
            {"cluster.dispatch",Role::ClusterDispatch},
            {"cluster.commands",Role::ClusterCommands},
            {"cluster.draws",Role::ClusterDrawRecords},
            {"cluster.instances",Role::ClusterInstances},
            {"cluster.sections",Role::ClusterSections},
            {"cluster.state",Role::ClusterState},
            {"cluster.controls",Role::ClusterControls},
            {"cluster.metadata",Role::ClusterMetadata},
            {"cluster.diagnostic",Role::ClusterDiagnostic},

            {"area_shadow.raw", Role::AreaShadowRaw},
            {"area_shadow.history_read", Role::AreaShadowHistoryRead},
            {"area_shadow.history_write", Role::AreaShadowHistoryWrite},
            {"world.metadata",Role::WorldMetadata},{"world.lights",Role::WorldLights},
            {"world.rays",Role::WorldRays},
            {"world.irradiance_read",Role::WorldIrradianceRead},
            {"world.irradiance_write",Role::WorldIrradianceWrite},
            {"world.distance_read",Role::WorldDistanceRead},
            {"world.distance_write",Role::WorldDistanceWrite},
            {"world.query",Role::WorldQuery},

            {"ssgi.probe_anchors", Role::ProbeAnchors},
            {"ssgi.probe_radiance", Role::ProbeRadiance},
            {"ssgi.probe_filtered", Role::ProbeFiltered},
            {"ssgi.probe_coefficients", Role::ProbeCoefficients},
            {"ssgi.probe_mask", Role::ProbeMask},

            {"frame.scene_color", Role::SceneColor}, {"frame.gbuffer", Role::GBuffer},
            {"shadow.directional", Role::DirectionalShadow}, {"shadow.spot", Role::SpotShadow},
            {"shadow.point", Role::PointShadow}, {"frame.capture", Role::CaptureOutput},
            {"frame.debug", Role::DebugViewOutput}, {"path_trace.output", Role::SceneHdr},
            {"path_trace.history", Role::PathTraceHistory}, {"path_trace.guide", Role::PathTraceGuide},
            {"ssgi.filtered_history", Role::GiFilteredHistoryRead}, {"ssgi.filtered_output", Role::GiFilteredHistoryWrite},
            {"ssgi.history", Role::GiHistoryRead}, {"ssgi.output", Role::GiHistoryWrite},
            {"taa.history", Role::TemporalAaHistoryRead}, {"taa.output", Role::TemporalAaOutput},
            {"water.history", Role::WaterHistory}, {"water.scratch", Role::WaterScratch},
            {"water.output", Role::WaterOutput},
            {"scene.geometry", Role::SceneGeometry}, {"scene.instances", Role::SceneInstances},
            {"scene.scratch", Role::SceneScratch}, {"scene.blas", Role::SceneBlas}, {"scene.tlas", Role::SceneTlas},
        };

        PipelinePortContract Texture(Role role, Usage usage = Usage::Sampled, Scope scope = {})
        {
            PipelinePortContract port; port.frame_role = role; port.usage = usage; port.scope = scope;
            port.stage = usage == Usage::Sampled ? Stage::FragmentShader : Stage::None;
            port.loads = {RenderGraphAttachmentOp::None};
            if (role == Role::GBuffer) port.layout = RendererFrameTargets::BuildDesc(RenderTargetName::GBuffer, 1, 1);
            if (role == Role::DirectionalShadow) port.layout = RendererFrameTargets::BuildDesc(RenderTargetName::DirectionalShadow, 1, 1);
            if (role == Role::SpotShadow) port.layout = RendererFrameTargets::BuildDesc(RenderTargetName::SpotShadow, 1, 1);
            if (role == Role::PointShadow) port.layout = RendererFrameTargets::BuildDesc(RenderTargetName::PointShadow, 1, 1);
            if (role == Role::TemporalAaHistoryRead || role == Role::TemporalAaOutput) port.layout = TemporalAaPass::DescribeHistory(1, 1);
            if (role == Role::TemporalAaHistoryRead) port.required_provider = "taa.history";
            if (role == Role::TemporalAaOutput) port.required_provider = "taa.output";
            if (role == Role::PathTraceHistory) port.required_provider = "path_trace.history";
            if (role == Role::PathTraceGuide && usage == Usage::StorageWrite) port.required_provider = "path_trace.guide";
            if (role == Role::SceneHdr || role == Role::PathTraceHistory || role == Role::PathTraceGuide) port.formats = {TextureFormat::TEXTURE_FORMAT_RGBA16F};
            if (role == Role::ScreenSpaceAoRaw || role == Role::ScreenSpaceAoFiltered) port.formats = {TextureFormat::TEXTURE_FORMAT_R8_UNORM};
            if (role == Role::SceneColor || role == Role::CaptureOutput || role == Role::DebugViewOutput) port.formats = {TextureFormat::TEXTURE_FORMAT_RGBA8_SRGB};
            return port;
        }
        PipelinePortContract Group(Role role, Kind kind, Usage usage, Stage stage = Stage::None)
        {
            PipelinePortContract port; port.kind = kind; port.usage = usage; port.stage = stage;
            port.frame_role = role; port.loads = {RenderGraphAttachmentOp::None}; return port;
        }
    }

    std::optional<RenderFrameResourceRole> FindRenderFrameProviderRole(std::string_view provider)
    {
        for (const auto &entry : kProviders) if (provider == entry.name) return entry.role;
        return {};
    }

    NativePipelinePassCatalog CreateRenderFramePassCatalog(const RenderFramePassFactory &factory)
    {
        NativePipelinePassCatalog catalog;
        const auto add = [&](FixedRenderPassId id, NativePipelinePassContract contract) {
            contract.native_key = static_cast<uint64_t>(id); contract.max_instances = 1;
            if (id == FixedRenderPassId::ScreenSpaceGiFilter || id == FixedRenderPassId::HierarchicalDepthReduce || id == FixedRenderPassId::ToneMap || id == FixedRenderPassId::RayTracingToneMap ||
                id == FixedRenderPassId::ScreenSpaceAoEstimate || id == FixedRenderPassId::ScreenSpaceAoFilter)
                contract.max_instances = 0;
            contract.retained_external_reads = true;
            if (factory && !contract.external)
                contract.create = [factory, id](const auto &bindings, auto &error) { return factory(id, bindings, error); };
            std::string error;
            if (!catalog.Register(std::move(contract), error)) throw std::logic_error(error);
        };
        const auto shadow = [&](FixedRenderPassId id, const char *type, Role role) {
            NativePipelinePassContract c; c.type = type; c.owner = "Render/ShadowPass"; c.tags = {"render", "shadow"};
            c.outputs["depth"] = Texture(role, Usage::DepthAttachment); add(id, std::move(c));
        };
        shadow(FixedRenderPassId::DirectionalShadow, "render.directional_shadow", Role::DirectionalShadow);
        shadow(FixedRenderPassId::SpotShadow, "render.spot_shadow", Role::SpotShadow);
        shadow(FixedRenderPassId::PointShadow, "render.point_shadow", Role::PointShadow);
        NativePipelinePassContract c;
        c.type = "render.gbuffer"; c.owner = "Render/SceneDrawRecorder"; c.tags = {"render", "geometry"};
        c.parameters["instancing"] = {PipelineParameterContract::Kind::Boolean, data::PipelineParameter{true}};
        c.parameters["draw_policy"] = {PipelineParameterContract::Kind::Integer, data::PipelineParameter{int64_t{0}}, 0.0, 2.0};
        c.parameters["draw_policy"].impact = PipelineParameterContract::Impact::RecordingOnly;
        c.parameters["instancing"].impact = PipelineParameterContract::Impact::RecordingOnly;
        for (const auto *metric : {"instance_batches", "instanced_objects", "scalar_draws",
                                  "instance_allocation_fallbacks", "instance_abi_unavailable"})
            c.metrics.push_back({metric, GraphMetricUnit::Count, GraphMetricAggregation::Sum, "SceneDrawRecorder"});
        c.metrics.push_back({"instance_upload_bytes", GraphMetricUnit::Bytes, GraphMetricAggregation::Sum, "SceneDrawRecorder"});
        for (const auto reason : kSceneBatchBreakMetricIds)
            c.metrics.push_back({std::string(reason), GraphMetricUnit::Count,
                                 GraphMetricAggregation::Sum, "SceneDrawListBuilder"});
        for(const auto &[name,role,usage,stage]:std::array{
            std::tuple{"cg4_commands",Role::ClusterCommands,Usage::IndirectArguments,Stage::DrawIndirect},
            std::tuple{"cg4_instances_vs",Role::ClusterInstances,Usage::StorageRead,Stage::VertexShader},
            std::tuple{"cg4_instances_fs",Role::ClusterInstances,Usage::StorageRead,Stage::FragmentShader},
            std::tuple{"cg4_draws_vs",Role::ClusterDrawRecords,Usage::StorageRead,Stage::VertexShader},
            std::tuple{"cg4_draws_fs",Role::ClusterDrawRecords,Usage::StorageRead,Stage::FragmentShader}})
        {auto p=Group(role,Kind::Buffer,usage,stage);p.optional=true;c.inputs[name]=p;}
        c.outputs["gbuffer"] = Texture(Role::GBuffer, Usage::ColorAttachment); add(FixedRenderPassId::GBuffer, std::move(c));
        c = {}; c.type = "render.ssao_estimate"; c.owner = "Render/ScreenSpaceAoPass";
        c.inputs["gbuffer"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(2, true));
        c.outputs["ao"] = Texture(Role::ScreenSpaceAoRaw, Usage::ColorAttachment); add(FixedRenderPassId::ScreenSpaceAoEstimate, std::move(c));
        c = {}; c.type = "render.ssao_filter"; c.owner = "Render/ScreenSpaceAoPass";
        c.inputs["raw"] = Texture(Role::ScreenSpaceAoRaw);
        c.inputs["gbuffer"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(2, true));
        c.outputs["ao"] = Texture(Role::ScreenSpaceAoFiltered, Usage::ColorAttachment); add(FixedRenderPassId::ScreenSpaceAoFilter, std::move(c));
        c = {}; c.type = "render.deferred_lighting"; c.owner = "Render/DeferredLightingPass";
        c.parameters["clustered_lighting"] = {PipelineParameterContract::Kind::Boolean, data::PipelineParameter{true}};
        c.parameters["cluster_tile_size"] = {PipelineParameterContract::Kind::Integer, data::PipelineParameter{int64_t{64}}, 16.0, 256.0};
        c.parameters["cluster_depth_slices"] = {PipelineParameterContract::Kind::Integer, data::PipelineParameter{int64_t{16}}, 1.0, 32.0};
        c.parameters["cluster_max_lights"] = {PipelineParameterContract::Kind::Integer, data::PipelineParameter{int64_t{128}}, 0.0, 1024.0};
        c.parameters["cluster_index_budget"] = {PipelineParameterContract::Kind::Integer, data::PipelineParameter{int64_t{1048576}}, 0.0, 1048576.0};
        for (auto &[name, parameter] : c.parameters)
            parameter.impact = PipelineParameterContract::Impact::RecordingOnly;
        for (const auto *metric : {"clustered_lighting", "admitted_lights", "light_admission_omitted",
                                  "cluster_count", "cluster_overflow", "cluster_max_list",
                                  "cluster_mean_list", "cluster_p95_list", "cluster_assignment_reused",
                                  "cluster_storage_fallback", "area_lights", "area_shadow_samples", "area_shadow_reconstructed"})
            c.metrics.push_back({metric, GraphMetricUnit::Count, GraphMetricAggregation::Sum, "ClusteredLighting"});
        c.metrics.push_back({"cluster_storage_bytes", GraphMetricUnit::Bytes, GraphMetricAggregation::Sum, "ClusteredLighting"});
        for (const auto *metric : {"cluster_assignment_cpu_ms", "cluster_upload_cpu_ms"})
            c.metrics.push_back({metric, GraphMetricUnit::Milliseconds, GraphMetricAggregation::Sum, "ClusteredLighting"});
        c.inputs["gbuffer"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(0b1000111, true));
        c.inputs["directional"] = Texture(Role::DirectionalShadow); c.inputs["spot"] = Texture(Role::SpotShadow); c.inputs["point"] = Texture(Role::PointShadow);
        c.inputs["ao"] = Texture(Role::ScreenSpaceAoFiltered); c.inputs["ao"].optional = true;
        c.inputs["tlas"] = Group(Role::SceneTlas, Kind::AccelerationStructure, Usage::AccelerationStructureRead, Stage::FragmentShader); c.inputs["tlas"].optional = true;
        c.outputs["hdr"] = Texture(Role::SceneHdr, Usage::ColorAttachment);
        auto gi_lighting = c;
        auto &many_lights = c.parameters["many_lights"];
        many_lights = {PipelineParameterContract::Kind::Integer, data::PipelineParameter{int64_t{0}}, 0.0, 2.0};
        many_lights.impact = PipelineParameterContract::Impact::RecordingOnly;
        for (const auto *metric : {"many_lights_requested", "many_lights_active", "many_lights_dense_clusters",
                                   "many_lights_slice_clusters", "many_lights_fallback", "many_lights_candidates",
                                   "many_lights_samples", "many_lights_diagnostic"})
            c.metrics.push_back({metric, GraphMetricUnit::Count, GraphMetricAggregation::Sum, "ManyLights"});
        add(FixedRenderPassId::DeferredLighting, std::move(c));
        gi_lighting.type = "render.gi_lighting";
        gi_lighting.inputs["gbuffer"].scope = Scope::Colors(0b1100111, true);
        gi_lighting.inputs["area_shadow"] = Texture(Role::AreaShadowHistoryWrite, Usage::Sampled, Scope::Colors(0b111));
        gi_lighting.inputs["area_shadow"].layout = AreaShadowPass::Describe(true, 2, 2);
        gi_lighting.inputs["area_shadow"].optional = true;
        gi_lighting.outputs["hdr"].frame_role = Role::GiLighting;
        auto bundle = RendererFrameTargets::DescribeSceneHdr(1, 1);
        bundle.color_attachments.resize(3, bundle.color_attachments.front());
        gi_lighting.outputs["hdr"].layout = bundle;
        add(FixedRenderPassId::GiLighting, std::move(gi_lighting));
        c = {}; c.type = "render.gi_irradiance"; c.owner = "Render/GiComposePass";
        c.inputs["gbuffer"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(5));
        c.outputs["irradiance"] = Texture(Role::SceneHdr, Usage::ColorAttachment);
        c.outputs["irradiance"].frame_role = Role::GiIrradiance;
        for (const auto *name : {"irradiance_r", "irradiance_g", "irradiance_b", "confidence"})
        {
            c.parameters[name] = {PipelineParameterContract::Kind::Number, data::PipelineParameter{0.0}, 0.0,
                std::string_view(name) == "confidence" ? 1.0 : 65504.0};
            c.parameters[name].impact = PipelineParameterContract::Impact::RecordingOnly;
        }
        add(FixedRenderPassId::GiIrradiance, std::move(c));
        c = {}; c.type = "render.gi_compose"; c.owner = "Render/GiComposePass";
        c.inputs["lighting"] = Texture(Role::GiLighting); c.inputs["lighting"].layout = bundle;
        c.inputs["irradiance"] = Texture(Role::SceneHdr); c.inputs["irradiance"].frame_role = Role::GiIrradiance;
        c.inputs["gbuffer"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(5));
        c.outputs["hdr"] = Texture(Role::SceneHdr, Usage::ColorAttachment);
        c.parameters["requested_mode"] = {PipelineParameterContract::Kind::Integer, data::PipelineParameter{int64_t{0}}, 0.0, 3.0};
        c.parameters["requested_mode"].impact = PipelineParameterContract::Impact::RecordingOnly;
        for (const auto *name : {"rays", "steps", "history_samples"})
        {
            c.parameters[name] = {PipelineParameterContract::Kind::Integer, data::PipelineParameter{int64_t{16}}, 1.0, 256.0};
            c.parameters[name].impact = PipelineParameterContract::Impact::RecordingOnly;
        }
        c.parameters["trace_distance"] = {PipelineParameterContract::Kind::Number, data::PipelineParameter{8.0}, 0.01, 1000.0};
        c.parameters["trace_distance"].impact = PipelineParameterContract::Impact::RecordingOnly;
        for (const auto *metric : {"gi_requested_mode", "gi_effective_mode", "gi_fallback_reason", "gi_unknown_coverage", "gi_reset_reason"})
            c.metrics.push_back({metric, GraphMetricUnit::Count, GraphMetricAggregation::Latest, "GI0"});
        auto ssgi_compose = c; ssgi_compose.type = "render.ssgi_compose";
        add(FixedRenderPassId::GiCompose, std::move(c));
        add(FixedRenderPassId::ScreenSpaceGiCompose, std::move(ssgi_compose));
        c = {}; c.type = "render.hiz_initialize"; c.owner = "Render/HierarchicalDepthPass";
        c.required_capabilities = {"hiz_rg32f"}; c.side_effect = true;
        c.inputs["source"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(0, true));
        PipelinePortContract interval;
        interval.formats = {TextureFormat::TEXTURE_FORMAT_RG32F};
        interval.usage = Usage::ColorAttachment; interval.stage = Stage::None;
        c.outputs["interval"] = interval;
        add(FixedRenderPassId::HierarchicalDepthInitialize, std::move(c));
        c = {}; c.type = "render.hiz_reduce"; c.owner = "Render/HierarchicalDepthPass";
        c.required_capabilities = {"hiz_rg32f"}; c.side_effect = true;
        c.outputs["interval"] = interval;
        interval.usage = Usage::Sampled; interval.stage = Stage::FragmentShader;
        interval.loads = {RenderGraphAttachmentOp::None};
        c.inputs["source"] = interval;
        add(FixedRenderPassId::HierarchicalDepthReduce, std::move(c));
        c = {}; c.type = "render.ssgi_trace"; c.owner = "Render/ScreenSpaceGiPass";
        c.required_capabilities = {"ssgi"};
        c.inputs["gbuffer"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(0b100111));
        c.inputs["lighting"] = Texture(Role::GiLighting, Usage::Sampled, Scope::Colors(0b110)); c.inputs["lighting"].layout = bundle;
        for (auto name : {"depth0", "depth2", "depth4", "depth6"})
        { PipelinePortContract depth; depth.formats = {TextureFormat::TEXTURE_FORMAT_RG32F}; c.inputs[name] = depth; }
        c.outputs["raw"] = Texture(Role::GiLighting, Usage::ColorAttachment); c.outputs["raw"].frame_role = Role::SsgiRaw; c.outputs["raw"].layout = bundle;
        c.parameters["requested_mode"] = {PipelineParameterContract::Kind::Integer, data::PipelineParameter{int64_t{1}}, 0.0, 3.0};
        c.parameters["rays"] = {PipelineParameterContract::Kind::Integer, data::PipelineParameter{int64_t{8}}, 1.0, 32.0};
        c.parameters["steps"] = {PipelineParameterContract::Kind::Integer, data::PipelineParameter{int64_t{64}}, 1.0, 256.0};
        c.parameters["trace_distance"] = {PipelineParameterContract::Kind::Number, data::PipelineParameter{8.0}, 0.01, 1000.0};
        c.parameters["traversal"] = {PipelineParameterContract::Kind::Integer, data::PipelineParameter{int64_t{0}}, 0.0, 1.0};
        for (auto &[name, parameter] : c.parameters) parameter.impact = PipelineParameterContract::Impact::RecordingOnly;
        for (auto name : {"ssgi_rays", "ssgi_steps", "ssgi_traversal"})
            c.metrics.push_back({name, GraphMetricUnit::Count, GraphMetricAggregation::Latest, "ScreenSpaceGiPass"});
        auto masked = c; masked.type = "render.ssgi_masked";
        masked.inputs["acceptance"] = Texture(Role::ProbeMask);
        masked.inputs["acceptance"].formats = {TextureFormat::TEXTURE_FORMAT_R8_UNORM};
        masked.outputs["raw"].loads = {RenderGraphAttachmentOp::Load};
        masked.inputs["world"]=Texture(Role::WorldQuery); masked.inputs["world"].optional=true;
        add(FixedRenderPassId::ScreenSpaceGiMasked, std::move(masked));
        add(FixedRenderPassId::ScreenSpaceGiTrace, std::move(c));
        auto world_query=Texture(Role::WorldQuery);
        world_query.formats={TextureFormat::TEXTURE_FORMAT_RGBA16F};
        world_query.optional=true;
        const auto probe_port = [&](Role role, ScreenProbeTarget target, Usage usage = Usage::Sampled) {
            auto port = Texture(role, usage); port.layout = ScreenProbeGatherPass::DescribeTarget(target, 16, 16);
            port.required_provider = std::string("ssgi.probe_") +
                (target == ScreenProbeTarget::Anchors ? "anchors" : target == ScreenProbeTarget::Radiance ? "radiance" :
                 target == ScreenProbeTarget::Filtered ? "filtered" : target == ScreenProbeTarget::Coefficients ? "coefficients" : "mask");
            return port;
        };
        const auto probe = [&](FixedRenderPassId id, const char *type, ScreenProbeTarget target, Role role,
            std::initializer_list<const char *> inputs) {
            NativePipelinePassContract p; p.type = type; p.owner = "Render/ScreenProbeGatherPass"; p.required_capabilities = {"ssgi"};
            const auto trace = catalog.Find("render.ssgi_trace");
            p.parameters = trace->parameters;
            for (const auto *name : inputs)
            {
                if (std::string_view(name) == "anchors") p.inputs[name] = probe_port(Role::ProbeAnchors, ScreenProbeTarget::Anchors);
                else if (std::string_view(name) == "radiance") p.inputs[name] = probe_port(Role::ProbeRadiance, ScreenProbeTarget::Radiance);
                else if (std::string_view(name) == "filtered") p.inputs[name] = probe_port(Role::ProbeFiltered, ScreenProbeTarget::Filtered);
                else if (std::string_view(name) == "coefficients") p.inputs[name] = probe_port(Role::ProbeCoefficients, ScreenProbeTarget::Coefficients);
                else p.inputs[name] = trace->inputs.at(name);
            }
            p.outputs["result"] = probe_port(role, target, Usage::ColorAttachment);
            if (id == FixedRenderPassId::ScreenProbeGather)
            { p.outputs["result"] = trace->outputs.at("raw"); p.inputs["world"]=world_query; }
            if (id == FixedRenderPassId::ScreenProbeMask)
            { p.inputs["raw"] = trace->outputs.at("raw"); p.inputs["raw"].usage = Usage::Sampled; p.inputs["raw"].stage = Stage::FragmentShader; }
            p.metrics.push_back({"probe_payload", GraphMetricUnit::Bytes, GraphMetricAggregation::Latest, "ScreenProbeGatherPass"});
            p.metrics.push_back({"probe_ray_capacity", GraphMetricUnit::Count, GraphMetricAggregation::Latest, "ScreenProbeGatherPass"});
            add(id, std::move(p));
        };
        probe(FixedRenderPassId::ScreenProbePlace, "render.probe_place", ScreenProbeTarget::Anchors, Role::ProbeAnchors, {"gbuffer", "depth0"});
        probe(FixedRenderPassId::ScreenProbeTrace, "render.probe_trace", ScreenProbeTarget::Radiance, Role::ProbeRadiance, {"gbuffer", "lighting", "anchors", "depth0", "depth2", "depth4", "depth6"});
        probe(FixedRenderPassId::ScreenProbeFilter, "render.probe_filter", ScreenProbeTarget::Filtered, Role::ProbeFiltered, {"radiance"});
        probe(FixedRenderPassId::ScreenProbeIntegrate, "render.probe_integrate", ScreenProbeTarget::Coefficients, Role::ProbeCoefficients, {"filtered", "radiance", "anchors"});
        probe(FixedRenderPassId::ScreenProbeGather, "render.probe_gather", ScreenProbeTarget::Coefficients, Role::SsgiRaw, {"gbuffer", "lighting", "depth0", "anchors", "coefficients"});
        probe(FixedRenderPassId::ScreenProbeMask, "render.probe_mask", ScreenProbeTarget::Mask, Role::ProbeMask, {});
        c = {}; c.type = "render.ssgi_temporal"; c.owner = "Render/TemporalIrradiancePass";
        c.required_capabilities = {"ssgi"};
        c.inputs["gbuffer"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(0b110010));
        c.inputs["raw"] = Texture(Role::GiLighting, Usage::Sampled, Scope::Colors(0b11)); c.inputs["raw"].frame_role = Role::SsgiRaw; c.inputs["raw"].layout = bundle;
        c.inputs["depth0"] = {}; c.inputs["depth0"].formats = {TextureFormat::TEXTURE_FORMAT_RG32F};
        c.inputs["history"] = Texture(Role::SceneHdr, Usage::Sampled, Scope::Colors(0b1111));
        c.inputs["filtered_history"] = Texture(Role::GiFilteredHistoryRead);
        c.inputs["filtered_history"].formats = {TextureFormat::TEXTURE_FORMAT_RGBA16F};
        c.inputs["filtered_history"].optional = true; c.inputs["filtered_history"].required_provider = "ssgi.filtered_history";
        c.inputs["history"].frame_role = Role::GiHistoryRead; c.inputs["history"].formats.clear();
        c.inputs["history"].layout = TemporalIrradiancePass::DescribeHistory(1, 1); c.inputs["history"].required_provider = "ssgi.history";
        c.outputs["history"] = c.inputs["history"]; c.outputs["history"].usage = Usage::ColorAttachment; c.outputs["history"].stage = Stage::None;
        c.outputs["history"].frame_role = Role::GiHistoryWrite; c.outputs["history"].required_provider = "ssgi.output";
        c.parameters["enabled"] = {PipelineParameterContract::Kind::Boolean, data::PipelineParameter{true}};
        c.parameters["rotate_sequence"] = {PipelineParameterContract::Kind::Boolean, data::PipelineParameter{true}};
        c.parameters["requested_mode"] = {PipelineParameterContract::Kind::Integer, data::PipelineParameter{int64_t{1}}, 0.0, 3.0};
        c.parameters["max_samples"] = {PipelineParameterContract::Kind::Integer, data::PipelineParameter{int64_t{16}}, 1.0, 16.0};
        c.parameters["history_weight"] = {PipelineParameterContract::Kind::Number, data::PipelineParameter{0.9}, 0.0, 0.9};
        for (auto &[name, parameter] : c.parameters) parameter.impact = PipelineParameterContract::Impact::History;
        for (auto name : {"history_valid", "history_phase", "history_reset", "history_reset_count", "history_submitted_frames", "history_geometry_reactive_frames"})
            c.metrics.push_back({name, GraphMetricUnit::Count, GraphMetricAggregation::Latest, "TemporalIrradiancePass"});
        c.metrics.push_back({"history_payload", GraphMetricUnit::Bytes, GraphMetricAggregation::Latest, "TemporalIrradiancePass"});
        add(FixedRenderPassId::TemporalIrradiance, std::move(c));
        c = {}; c.type = "render.ssgi_filter"; c.owner = "Render/ScreenSpaceGiPass"; c.required_capabilities = {"ssgi"};
        c.inputs["gbuffer"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(0b100010));
        c.inputs["raw"] = Texture(Role::GiLighting, Usage::Sampled, Scope::Colors(0b10)); c.inputs["raw"].frame_role = Role::SsgiRaw; c.inputs["raw"].layout = bundle;
        c.inputs["source"] = Texture(Role::SceneHdr, Usage::Sampled, Scope::Colors(1)); c.inputs["source"].frame_role.reset();
        c.inputs["source"].formats.clear();
        c.inputs["depth0"] = {}; c.inputs["depth0"].formats = {TextureFormat::TEXTURE_FORMAT_RG32F};
        c.outputs["filtered"] = Texture(Role::SceneHdr, Usage::ColorAttachment); c.outputs["filtered"].frame_role = Role::SsgiFiltered;
        c.parameters["axis"] = {PipelineParameterContract::Kind::Integer, data::PipelineParameter{int64_t{0}}, 0.0, 1.0};
        auto resolve = c; resolve.type = "render.ssgi_resolve"; resolve.parameters.clear();
        resolve.outputs.erase("filtered"); resolve.outputs["irradiance"] = Texture(Role::SceneHdr, Usage::ColorAttachment); resolve.outputs["irradiance"].frame_role = Role::GiIrradiance;
        add(FixedRenderPassId::ScreenSpaceGiFilter, std::move(c));
        add(FixedRenderPassId::ScreenSpaceGiResolve, std::move(resolve));
        c = {}; c.type = "render.height_fog"; c.owner = "Render/HeightFogPass";
        c.inputs["gbuffer"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(0, true));
        c.outputs["hdr"] = Texture(Role::SceneHdr, Usage::ColorAttachment); c.outputs["hdr"].loads = {RenderGraphAttachmentOp::Load};
        add(FixedRenderPassId::HeightFog, std::move(c));
        c = {}; c.type = "render.temporal_aa"; c.owner = "Render/TemporalAaPass";
        c.inputs["tlas"] = Group(Role::SceneTlas, Kind::AccelerationStructure, Usage::AccelerationStructureRead, Stage::FragmentShader);
        c.inputs["tlas"].optional = true;
        c.inputs["hdr"] = Texture(Role::SceneHdr); c.inputs["gbuffer"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(0b110010));
        c.inputs["history"] = Texture(Role::TemporalAaHistoryRead); c.outputs["color"] = Texture(Role::TemporalAaOutput, Usage::ColorAttachment);
        c.parameters["history_weight_scale"] = {PipelineParameterContract::Kind::Number, data::PipelineParameter{1.0}, 0.0, 1.0};
        c.parameters["history_weight_scale"].impact = PipelineParameterContract::Impact::History;
        c.parameters["full_stationary_history"] = {PipelineParameterContract::Kind::Boolean, data::PipelineParameter{false}};
        c.parameters["full_stationary_history"].impact = PipelineParameterContract::Impact::History;
        c.metrics.push_back({"stationary_samples", GraphMetricUnit::Count, GraphMetricAggregation::Sum, "TemporalAaPass"});
        add(FixedRenderPassId::TemporalAaResolve, std::move(c));
        c = {}; c.type = "render.path_trace"; c.owner = "Render/PathTracingPass"; c.required_capabilities = {"path_tracing"}; c.tags = {"render", "path_tracing"};
        c.inputs["history"] = Texture(Role::PathTraceHistory, Usage::StorageRead); c.inputs["history"].stage = Stage::RayTracingShader;
        c.inputs["geometry"] = Group(Role::SceneGeometry, Kind::Buffer, Usage::StorageRead, Stage::RayTracingShader);
        c.inputs["tlas"] = Group(Role::SceneTlas, Kind::AccelerationStructure, Usage::AccelerationStructureRead, Stage::RayTracingShader);
        c.outputs["hdr"] = Texture(Role::SceneHdr, Usage::StorageWrite); c.outputs["hdr"].stage = Stage::RayTracingShader;
        c.outputs["hdr"].required_provider = "path_trace.output";
        c.outputs["guide"] = Texture(Role::PathTraceGuide, Usage::StorageWrite); c.outputs["guide"].stage = Stage::RayTracingShader;
        add(FixedRenderPassId::RayTracingPathTrace, std::move(c));
        c = DescribeToneMapPipelineContract(); c.type = "render.raster_tone_map";
        c.inputs["hdr"].frame_role = Role::SceneHdr; c.inputs["selection"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(8));
        c.outputs["color"].frame_role = Role::SceneColor; c.outputs["color"].loads = {RenderGraphAttachmentOp::None};
        add(FixedRenderPassId::ToneMap, std::move(c));
        c = DescribeToneMapPipelineContract(); c.type = "render.path_trace_tone_map";
        c.inputs["hdr"].frame_role = Role::SceneHdr; c.inputs["guide"] = Texture(Role::PathTraceGuide);
        c.outputs["color"].frame_role = Role::SceneColor; c.outputs["color"].loads = {RenderGraphAttachmentOp::None};
        add(FixedRenderPassId::RayTracingToneMap, std::move(c));
        for (const bool debug : {false, true})
        {
            c = {}; c.type = debug ? "render.debug_view" : "render.capture_view"; c.owner = "Render/CaptureViewPass";
            c.inputs["gbuffer"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(0b11111, true));
            c.inputs["temporal_identity"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(0b100000));
            c.inputs["temporal_identity"].optional = true;
            c.inputs["taa_current"] = Texture(Role::TemporalAaOutput, Usage::Sampled, Scope::Colors(1));
            c.inputs["taa_previous"] = Texture(Role::TemporalAaHistoryRead, Usage::Sampled, Scope::Colors(7));
            c.inputs["taa_current"].optional = c.inputs["taa_previous"].optional = true;
            c.inputs["directional"] = Texture(Role::DirectionalShadow); c.inputs["spot"] = Texture(Role::SpotShadow); c.inputs["point"] = Texture(Role::PointShadow);
            c.inputs["ao_raw"] = Texture(Role::ScreenSpaceAoRaw); c.inputs["ao_filtered"] = Texture(Role::ScreenSpaceAoFiltered); c.inputs["hdr"] = Texture(Role::SceneHdr);
            c.inputs["gi_lighting"] = Texture(Role::GiLighting, Usage::Sampled, Scope::Colors(2));
            c.inputs["gi_lighting"].layout = bundle;
            c.inputs["gi_irradiance"] = Texture(Role::SceneHdr); c.inputs["gi_irradiance"].frame_role = Role::GiIrradiance;
            PipelinePortContract hiz; hiz.optional = true;
            c.inputs["hiz"] = hiz;
            auto raw = hiz; raw.frame_role = Role::SsgiRaw; raw.scope = Scope::Colors(0b111);
            c.inputs["ssgi_raw"] = raw;
            auto filtered = hiz; filtered.frame_role = Role::SsgiFiltered;
            c.inputs["ssgi_filtered"] = filtered;
            auto temporal = hiz; temporal.frame_role = Role::GiHistoryWrite; temporal.scope = Scope::Colors(0b11);
            c.inputs["ssgi_temporal"] = temporal;
            auto probe_diagnostic = hiz;
            probe_diagnostic.frame_role = Role::ProbeAnchors; probe_diagnostic.scope = Scope::Colors(1);
            c.inputs["probe_anchors"] = probe_diagnostic;
            probe_diagnostic.frame_role = Role::ProbeRadiance; probe_diagnostic.scope = Scope::Colors(3);
            c.inputs["probe_radiance"] = probe_diagnostic;
            probe_diagnostic.frame_role = Role::ProbeMask; probe_diagnostic.scope = Scope::Colors(1);
            c.inputs["probe_acceptance"] = probe_diagnostic;
            probe_diagnostic.frame_role=Role::WorldIrradianceWrite;c.inputs["world_irradiance"]=probe_diagnostic;
            probe_diagnostic.frame_role=Role::WorldDistanceWrite;c.inputs["world_distance"]=probe_diagnostic;
            probe_diagnostic.frame_role=Role::WorldQuery;c.inputs["world_query"]=probe_diagnostic;
            probe_diagnostic.frame_role=Role::WorldRays;c.inputs["world_rays"]=probe_diagnostic;
            c.inputs["area_raw"] = Texture(Role::AreaShadowRaw); c.inputs["area_raw"].optional = true;
            c.inputs["area_visibility"] = Texture(Role::AreaShadowHistoryWrite);
            c.inputs["area_visibility"].layout = AreaShadowPass::Describe(true, 2, 2);
            c.inputs["area_visibility"].optional = true;
            for (auto name : {"ao_raw", "ao_filtered", "hdr", "gi_lighting", "gi_irradiance"}) c.inputs[name].optional = true;
            c.outputs["color"] = Texture(debug ? Role::DebugViewOutput : Role::CaptureOutput, Usage::ColorAttachment);
            c.failure_policy = RenderGraphPassFailurePolicy::Optional;
            add(debug ? FixedRenderPassId::DebugView : FixedRenderPassId::CaptureView, std::move(c));
        }
        c = {}; c.type = "render.editor_composite"; c.owner = "Application/EditorComposite";
        c.inputs["color"] = Texture(Role::SceneColor);
        c.inputs["capture"] = Texture(Role::CaptureOutput); c.inputs["capture"].optional = true;
        c.inputs["debug"] = Texture(Role::DebugViewOutput); c.inputs["debug"].optional = true;
        c.inputs["capture"].stage = c.inputs["debug"].stage = Stage::None;
        c.external = c.terminal = c.side_effect = true; add(FixedRenderPassId::EditorComposite, std::move(c));
        c = {}; c.type = "render.blas_build"; c.owner = "Render/RayTracingScene"; c.side_effect = true; c.required_capabilities = {"ray_tracing"};
        c.inputs["geometry"] = Group(Role::SceneGeometry, Kind::Buffer, Usage::AccelerationStructureBuildInput);
        c.outputs["scratch"] = Group(Role::SceneScratch, Kind::Buffer, Usage::StorageWrite);
        c.outputs["blas"] = Group(Role::SceneBlas, Kind::AccelerationStructure, Usage::AccelerationStructureBuildOutput);
        add(FixedRenderPassId::RayTracingBlasBuild, std::move(c));
        c = {}; c.type = "render.tlas_build"; c.owner = "Render/RayTracingScene"; c.side_effect = true; c.required_capabilities = {"ray_tracing"};
        c.inputs["blas"] = Group(Role::SceneBlas, Kind::AccelerationStructure, Usage::AccelerationStructureBuildInput);
        c.inputs["instances"] = Group(Role::SceneInstances, Kind::Buffer, Usage::AccelerationStructureBuildInput);
        c.outputs["scratch"] = Group(Role::SceneScratch, Kind::Buffer, Usage::StorageWrite);
        c.outputs["tlas"] = Group(Role::SceneTlas, Kind::AccelerationStructure, Usage::AccelerationStructureBuildOutput);
        add(FixedRenderPassId::RayTracingTlasBuild, std::move(c));
        const auto world_port=[&](Role role,WorldGiTarget kind,Usage usage=Usage::Sampled) {
            auto p=Texture(role,usage); p.layout=WorldIrradiancePass::DescribeTarget(kind);
            if(kind==WorldGiTarget::Query)p.layout.reset();
            p.formats={kind==WorldGiTarget::DistanceRead||kind==WorldGiTarget::DistanceWrite?TextureFormat::TEXTURE_FORMAT_RG32F:TextureFormat::TEXTURE_FORMAT_RGBA16F};
            p.loads={RenderGraphAttachmentOp::None};return p;
        };
        c={};c.type="render.world_trace";c.owner="Render/WorldIrradiancePass";c.required_capabilities={"world_irradiance"};
        c.inputs["lights"]=Group(Role::WorldLights,Kind::Buffer,Usage::StorageRead,Stage::RayTracingShader);
        c.inputs["geometry"]=Group(Role::SceneGeometry,Kind::Buffer,Usage::StorageRead,Stage::RayTracingShader);
        c.inputs["tlas"]=Group(Role::SceneTlas,Kind::AccelerationStructure,Usage::AccelerationStructureRead,Stage::RayTracingShader);
        c.outputs["rays"]=world_port(Role::WorldRays,WorldGiTarget::Rays,Usage::StorageWrite);c.outputs["rays"].stage=Stage::RayTracingShader;
        c.parameters["origin_x"]={PipelineParameterContract::Kind::Number,data::PipelineParameter{-15.5}};
        c.parameters["origin_y"]={PipelineParameterContract::Kind::Number,data::PipelineParameter{.1}};
        c.parameters["origin_z"]={PipelineParameterContract::Kind::Number,data::PipelineParameter{-15.5}};
        c.parameters["spacing"]={PipelineParameterContract::Kind::Number,data::PipelineParameter{1.0},.1,10};
        c.parameters["distance"]={PipelineParameterContract::Kind::Number,data::PipelineParameter{20.0},10,1000};
        c.parameters["hysteresis"]={PipelineParameterContract::Kind::Number,data::PipelineParameter{.8},0,.95};
        c.parameters["normal_bias"]={PipelineParameterContract::Kind::Number,data::PipelineParameter{.05},0,.1};
        c.parameters["view_bias"]={PipelineParameterContract::Kind::Number,data::PipelineParameter{.02},0,.1};
        c.parameters["updates"]={PipelineParameterContract::Kind::Integer,data::PipelineParameter{int64_t{512}},1,512};
        c.parameters["rays"]={PipelineParameterContract::Kind::Integer,data::PipelineParameter{int64_t{128}},32,128};
        c.parameters["max_age"]={PipelineParameterContract::Kind::Integer,data::PipelineParameter{int64_t{120}},24,4096};
        c.parameters["freeze"]={PipelineParameterContract::Kind::Boolean,data::PipelineParameter{false}};
        c.parameters["requested_mode"]={PipelineParameterContract::Kind::Integer,data::PipelineParameter{int64_t{3}},0,3};
        for(auto &[name,p]:c.parameters)p.impact=PipelineParameterContract::Impact::History;
        for(const auto *name:{"world_active","world_updates","world_primary_rays","world_shadow_ray_cap","world_initialized","world_frame","world_reset_count","world_admitted_lights","world_omitted_lights","world_fallback_reason","world_oldest_age","world_dirty","world_texture_allocation_available"})
            c.metrics.push_back({name,GraphMetricUnit::Count,GraphMetricAggregation::Latest,"WorldIrradiancePass"});
        c.metrics.push_back({"world_payload",GraphMetricUnit::Bytes,GraphMetricAggregation::Latest,"WorldIrradiancePass"});
        for(const char *name:{"world_texture_payload","world_texture_allocation"})c.metrics.push_back({name,GraphMetricUnit::Bytes,GraphMetricAggregation::Latest,"WorldIrradiancePass"});
        add(FixedRenderPassId::WorldTrace,std::move(c));
        c={};c.type="render.world_irradiance";c.owner="Render/WorldIrradiancePass";c.required_capabilities={"world_irradiance"};
        c.inputs["metadata"]=Group(Role::WorldMetadata,Kind::Buffer,Usage::StorageRead,Stage::FragmentShader);
        c.inputs["rays"]=world_port(Role::WorldRays,WorldGiTarget::Rays);
        c.inputs["previous"]=world_port(Role::WorldIrradianceRead,WorldGiTarget::IrradianceRead);
        c.outputs["atlas"]=world_port(Role::WorldIrradianceWrite,WorldGiTarget::IrradianceWrite,Usage::ColorAttachment);
        add(FixedRenderPassId::WorldIrradiance,c);
        c.type="render.world_distance";
        c.inputs["previous"]=world_port(Role::WorldDistanceRead,WorldGiTarget::DistanceRead);
        c.outputs["atlas"]=world_port(Role::WorldDistanceWrite,WorldGiTarget::DistanceWrite,Usage::ColorAttachment);
        add(FixedRenderPassId::WorldDistance,std::move(c));
        c={};c.type="render.world_query";c.owner="Render/WorldIrradiancePass";c.required_capabilities={"world_irradiance"};
        c.inputs["gbuffer"]=Texture(Role::GBuffer,Usage::Sampled,Scope::Colors(2));
        c.inputs["irradiance"]=world_port(Role::WorldIrradianceWrite,WorldGiTarget::IrradianceWrite);
        c.inputs["distance"]=world_port(Role::WorldDistanceWrite,WorldGiTarget::DistanceWrite);
        c.inputs["metadata"]=Group(Role::WorldMetadata,Kind::Buffer,Usage::StorageRead,Stage::FragmentShader);
        c.inputs["depth"]=Texture(Role::WorldDepth);c.inputs["depth"].formats={TextureFormat::TEXTURE_FORMAT_RG32F};
        c.outputs["query"]=world_port(Role::WorldQuery,WorldGiTarget::Query,Usage::ColorAttachment);
        add(FixedRenderPassId::WorldQuery,std::move(c));
        c = {}; c.type = "render.area_shadow_trace"; c.owner = "Render/AreaShadowPass";
        c.required_capabilities = {"area_shadow_reconstruction"};
        c.inputs["gbuffer"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(0b10));
        c.inputs["depth"].formats = {TextureFormat::TEXTURE_FORMAT_RG32F};
        c.inputs["tlas"] = Group(Role::SceneTlas, Kind::AccelerationStructure, Usage::AccelerationStructureRead, Stage::FragmentShader);
        c.outputs["raw"] = Texture(Role::AreaShadowRaw, Usage::ColorAttachment);
        c.outputs["raw"].layout = AreaShadowPass::Describe(false, 2, 2);
        c.parameters["enabled"] = {PipelineParameterContract::Kind::Boolean, data::PipelineParameter{true}};
        c.parameters["enabled"].impact = PipelineParameterContract::Impact::History;
        c.parameters["reference"] = {PipelineParameterContract::Kind::Boolean, data::PipelineParameter{false}};
        c.parameters["reference"].impact = PipelineParameterContract::Impact::History;
        for (const auto *metric : {"area_trace_samples", "area_history_valid", "area_history_resets", "area_history_phase"})
            c.metrics.push_back({metric, GraphMetricUnit::Count, GraphMetricAggregation::Latest, "AreaShadowPass"});
        c.metrics.push_back({"area_payload", GraphMetricUnit::Bytes, GraphMetricAggregation::Latest, "AreaShadowPass"});
        add(FixedRenderPassId::AreaShadowTrace, std::move(c));
        c = {}; c.type = "render.area_shadow_resolve"; c.owner = "Render/AreaShadowPass";
        c.required_capabilities = {"area_shadow_reconstruction"};
        c.inputs["gbuffer"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(0b110010));
        c.inputs["depth"].formats = {TextureFormat::TEXTURE_FORMAT_RG32F};
        c.inputs["raw"] = Texture(Role::AreaShadowRaw);
        c.inputs["previous"] = Texture(Role::AreaShadowHistoryRead, Usage::Sampled, Scope::Colors(0b111));
        c.inputs["previous"].layout = AreaShadowPass::Describe(true, 2, 2);
        c.outputs["history"] = Texture(Role::AreaShadowHistoryWrite, Usage::ColorAttachment, Scope::Colors(0b111));
        c.outputs["history"].layout = AreaShadowPass::Describe(true, 2, 2);
        add(FixedRenderPassId::AreaShadowResolve, std::move(c));

        const auto water_state = [](Role role, const char *provider, Usage usage = Usage::Sampled) {
            auto port = Texture(role, usage);
            port.layout = WaterTankPass::DescribeState();
            port.required_provider = provider;
            return port;
        };
        c = {}; c.type = "render.water_predict"; c.owner = "Render/WaterTankPass";
        c.parameters["freeze_frame"] = {PipelineParameterContract::Kind::Integer,
            data::PipelineParameter{int64_t{0}}, 0.0, 359.0};
        c.inputs["state"] = water_state(Role::WaterHistory, "water.history");
        c.outputs["next"] = water_state(Role::WaterScratch, "water.scratch", Usage::ColorAttachment);
        for (const auto *metric : {"water_grid_cells", "water_history_valid"})
            c.metrics.push_back({metric, GraphMetricUnit::Count, GraphMetricAggregation::Latest, "WaterTankPass"});
        c.metrics.push_back({"water_payload", GraphMetricUnit::Bytes, GraphMetricAggregation::Latest, "WaterTankPass"});
        c.metrics.push_back({"water_phase_ms", GraphMetricUnit::Milliseconds, GraphMetricAggregation::Latest, "WaterTankPass"});
        add(FixedRenderPassId::WaterPredict, std::move(c));

        c = {}; c.type = "render.water_integrate"; c.owner = "Render/WaterTankPass";
        c.inputs["state"] = water_state(Role::WaterScratch, "water.scratch");
        c.outputs["next"] = water_state(Role::WaterOutput, "water.output", Usage::ColorAttachment);
        add(FixedRenderPassId::WaterIntegrate, std::move(c));

        c = {}; c.type = "render.water_surface"; c.owner = "Render/WaterTankPass";
        c.inputs["state"] = water_state(Role::WaterOutput, "water.output");
        c.outputs["color"] = Texture(Role::SceneColor, Usage::ColorAttachment);
        c.outputs["color"].required_provider = "frame.scene_color";
        add(FixedRenderPassId::WaterSurface, c);
        c.type = "render.water_volume";
        c.inputs["hdr"] = Texture(Role::SceneHdr);
        c.inputs["gbuffer"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(0b11, true));
        add(FixedRenderPassId::WaterVolume, std::move(c));

        c = {}; c.type = "render.transparent"; c.owner = "Render/TransparentPass";
        c.inputs["gbuffer"] = Texture(Role::GBuffer, Usage::Sampled, Scope::Colors(0, true));
        c.outputs["hdr"] = Texture(Role::SceneHdr, Usage::ColorAttachment);
        c.outputs["hdr"].layout = RendererFrameTargets::DescribeSceneHdr(1, 1);
        c.outputs["hdr"].loads = {RenderGraphAttachmentOp::Load};
        c.metrics.push_back({"transparent_draws", GraphMetricUnit::Count, GraphMetricAggregation::Sum, "TransparentPass"});
        add(FixedRenderPassId::Transparent, c);

        // Both passes load lit HDR and sample only opaque depth.
        c.type = "render.particles"; c.owner = "Render/ParticlePass";
        c.metrics.clear();
        for (const auto *metric : {"particle_instances", "particle_draws", "particle_live"})
            c.metrics.push_back({metric, GraphMetricUnit::Count, GraphMetricAggregation::Sum, "ParticlePass"});
        c.metrics.push_back({"particle_bytes", GraphMetricUnit::Bytes, GraphMetricAggregation::Sum, "ParticlePass"});
        for (const auto *metric : {"particle_tick", "particle_sequence", "candle_tick", "candle_sequence"})
            c.metrics.push_back({metric, GraphMetricUnit::Count, GraphMetricAggregation::Latest, "ParticlePass"});
        for (const auto *metric : {"candle_tip_dx", "candle_tip_dy", "candle_tip_dz", "candle_size", "candle_brightness"})
            c.metrics.push_back({metric, GraphMetricUnit::Scalar, GraphMetricAggregation::Latest, "ParticlePass"});
        add(FixedRenderPassId::Particles, std::move(c));
        return catalog;
    }

    PipelineCompileEnvironment CreateRenderFrameEnvironment(RenderFrameConditions conditions,
                                                             uint32_t width, uint32_t height)
    {
        PipelineCompileEnvironment environment;
        environment.width = width;
        environment.height = height;
        // Declaration accounting includes mutually exclusive GI, path tracing and raster targets.
        // Preserve the 512 MiB allowance through 1080p and cap the scaled allowance at 2 GiB.
        constexpr uint64_t mib = 1024 * 1024;
        if (width <= 16384 && height <= 16384)
            environment.max_texture_bytes = std::clamp(uint64_t{width} * height * 256, 512 * mib, 2048 * mib);
        constexpr const char *names[]{"diagnostic_capture", "ray_query_shadow", "blas_build", "tlas_build", "path_trace", "debug_view", "ssao", "ssao_diagnostic", "taa", "height_fog", "world_updates", "area_shadow", "temporal_difference"};
        for (size_t i = 0; i < kRenderFrameConditionFields.size(); ++i)
            environment.features[names[i]] = conditions.*kRenderFrameConditionFields[i];
        environment.features["area_shadow"] = conditions.area_shadow_ready && conditions.ray_query_shadow;
        environment.features["gi_inputs"] = true;
          environment.features["cluster_gpu"] = false;
          environment.features["cluster_compare"] = false;
        environment.features["hiz_inputs"] = true;
        environment.features["ssgi_inputs"] = true;
        environment.features["ssgi_temporal_inputs"] = true;
        environment.features["screen_probe_inputs"] = true;
        for (uint32_t level = 0; level < HierarchicalDepth::MaxLevels; ++level)
            environment.features["hiz_level_" + std::to_string(level)] = true;
        environment.capabilities = {{"area_shadow_reconstruction", true}, {"world_irradiance", true}, {"ray_tracing", true}, {"path_tracing", true}, {"hiz_rg32f", true}, {"ssgi", true}};
        for (const auto &entry : kProviders)
        {
            PipelineImportProvider provider; const auto role = entry.role;
            provider.writable = role != Role::TemporalAaHistoryRead && role != Role::PathTraceHistory && role != Role::SceneGeometry && role != Role::SceneInstances;
            if(role>=Role::ClusterQueueA && role<=Role::ClusterMetadata){provider.kind=Kind::Buffer;provider.writable=role!=Role::ClusterInstances && role!=Role::ClusterSections && role!=Role::ClusterMetadata && role!=Role::ClusterControls;}
            else if(role==Role::ClusterDiagnostic){graphics::RenderTargetDesc desc{1,1};desc.color_attachments={{TextureFormat::TEXTURE_FORMAT_RGBA8_UNORM}};provider.texture=desc;}
            else if (role == Role::WaterHistory || role == Role::WaterScratch || role == Role::WaterOutput)
            {
                provider.texture = WaterTankPass::DescribeState();
                provider.writable = role != Role::WaterHistory;
            }
            else if (role >= Role::AreaShadowRaw && role <= Role::AreaShadowHistoryWrite)
            {
                provider.frame_extent = true; provider.frame_extent_shift = 1;
                provider.texture = AreaShadowPass::Describe(role != Role::AreaShadowRaw, 2, 2);
                provider.writable = role != Role::AreaShadowHistoryRead;
            }
            else if(role==Role::WorldMetadata||role==Role::WorldLights){provider.kind=Kind::Buffer;provider.writable=false;}
            else if(role>=Role::WorldRays && role<=Role::WorldQuery)
            {
                const auto kind=static_cast<WorldGiTarget>(uint8_t(role)-uint8_t(Role::WorldRays));
                provider.texture=WorldIrradiancePass::DescribeTarget(kind);
                provider.writable=role!=Role::WorldIrradianceRead&&role!=Role::WorldDistanceRead;
                if(role==Role::WorldQuery){provider.frame_extent=true;provider.frame_extent_shift=1;}
            }
            else if (role >= Role::ProbeAnchors && role <= Role::ProbeMask)
                provider.texture = ScreenProbeGatherPass::DescribeTarget(static_cast<ScreenProbeTarget>(static_cast<uint8_t>(role) - static_cast<uint8_t>(Role::ProbeAnchors)), 16, 16);
            else if (role == Role::GiFilteredHistoryRead || role == Role::GiFilteredHistoryWrite)
            {
                provider.frame_extent = true; provider.frame_extent_shift = 1;
                provider.writable = role == Role::GiFilteredHistoryWrite;
                provider.texture = RendererFrameTargets::DescribeSceneHdr(1, 1);
            }
            else if (role == Role::GiHistoryRead || role == Role::GiHistoryWrite)
            {
                provider.frame_extent = true; provider.frame_extent_shift = 1;
                provider.writable = role == Role::GiHistoryWrite;
                provider.texture = TemporalIrradiancePass::DescribeHistory(1, 1);
            }
            else if (role >= Role::SceneBlas) provider.kind = Kind::AccelerationStructure;
            else if (role >= Role::SceneGeometry) provider.kind = Kind::Buffer;
            else
            {
                provider.frame_extent = true;
                if (role == Role::SceneHdr || role == Role::PathTraceHistory || role == Role::PathTraceGuide)
                    provider.texture = RendererFrameTargets::DescribeSceneHdr(1, 1);
                else if (role == Role::TemporalAaHistoryRead || role == Role::TemporalAaOutput)
                    provider.texture = TemporalAaPass::DescribeHistory(1, 1);
                else
                {
                    RenderTargetName target = RenderTargetName::SceneColor;
                    switch (role)
                    {
                    case Role::GBuffer: target = RenderTargetName::GBuffer; break;
                    case Role::DirectionalShadow: target = RenderTargetName::DirectionalShadow; provider.frame_extent = false; break;
                    case Role::SpotShadow: target = RenderTargetName::SpotShadow; provider.frame_extent = false; break;
                    case Role::PointShadow: target = RenderTargetName::PointShadow; provider.frame_extent = false; break;
                    case Role::CaptureOutput: target = RenderTargetName::CaptureOutput; break;
                    case Role::DebugViewOutput: target = RenderTargetName::DebugViewOutput; break;
                    default: break;
                    }
                    provider.texture = RendererFrameTargets::BuildDesc(target, 1, 1);
                }
            }
            environment.providers[entry.name] = std::move(provider);
        }
        return environment;
    }

    CompiledRenderFramePlan CompileRenderFramePlan(std::shared_ptr<const data::PipelineArtifact> artifact,
        const NativePipelinePassCatalog &catalog, const PipelineCompileEnvironment &environment)
    {
        CompiledRenderFramePlan plan;
        auto sized_environment = environment;
        sized_environment.features["world_updates"]=sized_environment.features["world_updates"]&&WorldIrradiancePass::Requested(*artifact->document);
        sized_environment.features["area_shadow"] = sized_environment.features["area_shadow"] &&
            sized_environment.capabilities["area_shadow_reconstruction"] && AreaShadowPass::Requested(*artifact->document);
        for (const auto &entry : kProviders)
            if (entry.role >= Role::ProbeAnchors && entry.role <= Role::ProbeMask)
                sized_environment.providers.at(entry.name).texture = ScreenProbeGatherPass::DescribeTarget(
                    static_cast<ScreenProbeTarget>(static_cast<uint8_t>(entry.role) - static_cast<uint8_t>(Role::ProbeAnchors)), environment.width, environment.height);
        auto compiled = CompilePipelineArtifact(std::move(artifact), catalog, sized_environment);
        if (!compiled)
        {
            for (const auto &error : compiled.diagnostics)
                plan.compilation.diagnostics.push_back({RenderGraphDiagnosticCode::InvalidHandle, error.source + error.pointer + ": " + error.message, {}, {}, error.pointer});
            return plan;
        }
        plan.pipeline = std::move(compiled.pipeline); plan.compilation = plan.pipeline->compilation;
        const auto reject = [&](const std::string &field, const std::string &message) {
            plan.compilation.graph.reset();
            plan.compilation.diagnostics.push_back({RenderGraphDiagnosticCode::InvalidDeclaration,
                plan.pipeline->artifact->document->source + field + ": " + message, {}, {}, field});
        };
        const CompiledPipeline::Instance *presentation = nullptr;
        for (const auto &pass : plan.compilation.graph->Passes())
        {
            const auto &instance = plan.pipeline->instances.at(*pass.user_key);
            if (instance.contract->native_key == static_cast<uint64_t>(FixedRenderPassId::EditorComposite)) presentation = &instance;
        }
        if (!presentation) { reject("/passes", "scene pipeline requires its presentation terminal"); return plan; }
        for (const auto &[output, port, feature] : std::array{
            std::array<const char *, 3>{"scene_color", "color", ""},
            std::array<const char *, 3>{"capture", "capture", "diagnostic_capture"},
            std::array<const char *, 3>{"debug", "debug", "debug_view"}})
        {
            const auto requested = environment.features.find(feature);
            if (*feature && (requested == environment.features.end() || !requested->second)) continue;
            const auto found = plan.pipeline->exports.find(output);
            const auto input = presentation->bindings.inputs.find(port);
            if (found == plan.pipeline->exports.end() || input == presentation->bindings.inputs.end() || found->second != input->second)
            { reject(std::string("/exports/") + output, "requested output must match the presentation port"); return plan; }
        }
        const auto same_root = [](const auto &a, const auto &b) {
            return a.index() == b.index() && std::visit([](const auto &v) { return v.resource; }, a) == std::visit([](const auto &v) { return v.resource; }, b);
        };
        for (const auto &pass : plan.compilation.graph->Passes()) for (const auto &use : pass.uses)
        {
            if (std::any_of(plan.resources.begin(), plan.resources.end(), [&](const auto &r) { return r.handle == use.handle; })) continue;
            RenderFrameResourceImport binding; binding.role = Role::Count; binding.handle = use.handle;
            for (const auto &[name, root] : plan.pipeline->resources) if (same_root(root, use.handle))
            {
                if (name.starts_with("$imports."))
                {
                    const auto &provider = plan.pipeline->artifact->document->imports.at(name.substr(9)).provider;
                    if (const auto role = FindRenderFrameProviderRole(provider)) binding.role = *role;
                }
                else for (const auto &transient : plan.compilation.graph->Transients())
                    if (transient.name == name) binding.transient_key = transient.key;
                break;
            }
            plan.resources.push_back(binding);
        }
        return plan;
    }
}
