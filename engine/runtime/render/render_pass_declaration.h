#ifndef KPENGINE_RUNTIME_RENDER_RENDER_PASS_DECLARATION_H
#define KPENGINE_RUNTIME_RENDER_RENDER_PASS_DECLARATION_H

#include <array>
#include <functional>
#include <memory>
#include <string_view>
#include "data/pipeline_declaration.h"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "render_graph/render_graph.h"

namespace kpengine::render
{
    // Render-owned meaning for a physical frame resource. These roles are
    // attached while the graph is authored; execution never discovers them by
    // comparing resource names.
    enum class RenderFrameResourceRole : uint8_t
    {
        SceneColor,
        SceneHdr,
        GBuffer,
        DirectionalShadow,
        SpotShadow,
        PointShadow,
        CaptureOutput,
        DebugViewOutput,
        PathTraceHistory,
        PathTraceGuide,
        ScreenSpaceAoRaw,
        ScreenSpaceAoFiltered,
        TemporalAaHistoryRead,
        TemporalAaOutput,
        SceneGeometry,
        SceneInstances,
        SceneScratch,
        SceneBlas,
        SceneTlas,
        GiLighting,
        GiIrradiance,
        SsgiRaw,
        SsgiFiltered,
        GiHistoryRead,
        GiHistoryWrite,
        ProbeAnchors,
        ProbeRadiance,
        ProbeFiltered,
        ProbeCoefficients,
        ProbeMask,
        GiFilteredHistoryRead,
        GiFilteredHistoryWrite,

        WorldRays,
        WorldIrradianceRead,
        WorldIrradianceWrite,
        WorldDistanceRead,
        WorldDistanceWrite,
        WorldQuery,
        WorldDepth,
        WorldMetadata,
        WorldLights,
        AreaShadowRaw,
        AreaShadowHistoryRead,
        AreaShadowHistoryWrite,
        ClusterQueueA,
        ClusterQueueB,
        ClusterDispatch,
        ClusterCommands,
        ClusterDrawRecords,
        ClusterInstances,
        ClusterSections,
        ClusterState,
        ClusterControls,
        ClusterMetadata,
        ClusterDiagnostic,
        WaterHistory,
        WaterScratch,
        WaterOutput,
        Count,
    };

    using RenderFrameGraphResourceHandle = std::variant<
        GraphTextureHandle, GraphBufferHandle, GraphAccelerationStructureHandle>;

    struct RenderFrameResourceImport
    {
        RenderFrameResourceRole role = RenderFrameResourceRole::SceneColor;
        RenderFrameGraphResourceHandle handle;
        uint64_t transient_key = 0;
    };

    struct CompiledPipeline;

    struct CompiledRenderFramePlan
    {
        RenderGraphCompileResult compilation;
        std::shared_ptr<CompiledPipeline> pipeline;
        // Includes each graph-sanctioned version used by an enabled pass, plus
        // the initial imported handle for roles supplied by a frame owner.
        std::vector<RenderFrameResourceImport> resources;

        bool Succeeded() const noexcept { return compilation.Succeeded(); }
    };

    enum class FixedRenderPassId : uint8_t
    {
        DirectionalShadow,
        SpotShadow,
        PointShadow,
        GBuffer,
        ScreenSpaceAoEstimate,
        ScreenSpaceAoFilter,
        DeferredLighting,
        HeightFog,
        TemporalAaResolve,
        RayTracingPathTrace,
        ToneMap,
        RayTracingToneMap,
        CaptureView,
        DebugView,
        EditorComposite,
        RayTracingBlasBuild,
        RayTracingTlasBuild,
        GiLighting,
        GiIrradiance,
        GiCompose,
        HierarchicalDepthInitialize,
        HierarchicalDepthReduce,
        ScreenSpaceGiTrace,
        ScreenSpaceGiFilter,
        ScreenSpaceGiResolve,
        ScreenSpaceGiCompose,
        TemporalIrradiance,
        ScreenProbePlace,
        ScreenProbeTrace,
        ScreenProbeFilter,
        ScreenProbeIntegrate,
        ScreenProbeGather,
        ScreenProbeMask,
        ScreenSpaceGiMasked,
        WorldTrace,
        WorldIrradiance,
        WorldDistance,
        WorldQuery,
        AreaShadowTrace,
        AreaShadowResolve,
        WaterPredict,
        WaterIntegrate,
        WaterSurface,
        Transparent,
        WaterVolume,
        Particles,

        Count,
    };

    // The frame-start condition set. It is resolved once, before any pass runs,
    // and does not change while the frame is in flight.
    struct RenderFrameConditions
    {
        bool diagnostic_capture = false;
        bool ray_query_shadow = false;
        bool ray_tracing_blas_build = false;
        bool ray_tracing_tlas_build = false;
        bool ray_tracing_path_trace = false;
        bool debug_view = false;
        bool screen_space_ao = true;
        bool screen_space_ao_diagnostic = false;
        bool temporal_aa = true;
        bool height_fog = false;
        bool world_irradiance_ready = true;
        bool area_shadow_ready = false;
        bool temporal_difference = false;

        friend bool operator==(const RenderFrameConditions &,
                               const RenderFrameConditions &) = default;
    };

    inline constexpr std::array kRenderFrameConditionFields{
        &RenderFrameConditions::diagnostic_capture, &RenderFrameConditions::ray_query_shadow,
        &RenderFrameConditions::ray_tracing_blas_build, &RenderFrameConditions::ray_tracing_tlas_build,
        &RenderFrameConditions::ray_tracing_path_trace, &RenderFrameConditions::debug_view,
        &RenderFrameConditions::screen_space_ao, &RenderFrameConditions::screen_space_ao_diagnostic,
        &RenderFrameConditions::temporal_aa, &RenderFrameConditions::height_fog,
        &RenderFrameConditions::world_irradiance_ready,
        &RenderFrameConditions::area_shadow_ready,
        &RenderFrameConditions::temporal_difference,
    };
    inline constexpr std::size_t kRenderFrameVariantCount =
        std::size_t{1} << kRenderFrameConditionFields.size();

    constexpr std::size_t RenderFrameVariantIndex(const RenderFrameConditions &conditions) noexcept
    {
        std::size_t index = 0;
        for (std::size_t bit = 0; bit < kRenderFrameConditionFields.size(); ++bit)
            if (conditions.*kRenderFrameConditionFields[bit])
                index |= std::size_t{1} << bit;
        return index;
    }

    constexpr RenderFrameConditions DecodeRenderFrameVariant(std::size_t index) noexcept
    {
        RenderFrameConditions conditions{};
        for (std::size_t bit = 0; bit < kRenderFrameConditionFields.size(); ++bit)
            conditions.*kRenderFrameConditionFields[bit] = (index & (std::size_t{1} << bit)) != 0;
        return conditions;
    }

    struct CompiledPipeline;
    class NativePipelinePassCatalog;
    struct PipelineCompileEnvironment;
    struct PipelineInstanceBindings;
    class RenderGraphPassContext;
    using RenderFramePassFactory = std::function<std::function<bool(const RenderGraphPassContext &)>(
        FixedRenderPassId, const PipelineInstanceBindings &, std::string &)>;

    NativePipelinePassCatalog CreateRenderFramePassCatalog(const RenderFramePassFactory &factory = {});
    PipelineCompileEnvironment CreateRenderFrameEnvironment(RenderFrameConditions conditions,
                                                             uint32_t width = 1, uint32_t height = 1);
    CompiledRenderFramePlan CompileRenderFramePlan(
        std::shared_ptr<const data::PipelineArtifact> artifact,
        const NativePipelinePassCatalog &catalog, const PipelineCompileEnvironment &environment);
    std::optional<RenderFrameResourceRole> FindRenderFrameProviderRole(std::string_view provider);
}

#endif
