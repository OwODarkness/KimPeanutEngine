#pragma once
#include <array>
#include <memory>
#include <vector>
#include "render/gi/world_irradiance_cache.h"
#include "render/render_target.h"
#include "render/environment_frame_bindings.h"
#include "render/ray_tracing/ray_tracing_scene_view.h"
#include "render/render_graph/render_graph_executor.h"
#include "data/pipeline_declaration.h"

namespace kpengine::render
{
    class FrameContext;
    class PreparedRenderAssetCatalog;
    class FullscreenPassResources;
    class RenderCamera;
    enum class WorldGiStage : uint8_t { Trace, Irradiance, Distance, Query };
    enum class WorldGiTarget : uint8_t { Rays, IrradianceRead, IrradianceWrite, DistanceRead, DistanceWrite, Query };
    struct alignas(16) WorldGiConstants
    {
        Matrix4f inverse_projection, inverse_view;
        Vector4f extent, origin_spacing, policy;
        std::array<uint32_t, 4> update{}, age{};
    };
    static_assert(sizeof(WorldGiConstants) == 208);
    class WorldIrradiancePass final
    {
    public:
        static bool Requested(const data::PipelineDocument &);
        static graphics::RenderTargetDesc DescribeTarget(WorldGiTarget, uint32_t width = 1, uint32_t height = 1);
        bool PrepareResources(graphics::RenderBackend &, const PreparedRenderAssetCatalog &);
        bool EnsureTargets(graphics::RenderBackend &, uint32_t width, uint32_t height);
        bool PrepareFrameStorage(FrameContext &, const ray_tracing::RayTracingSceneView &);
        void ReleaseBindings(graphics::RenderBackend &);
        graphics::BufferHandle MetadataBuffer() const noexcept { return metadata_.buffer; }
        graphics::BufferHandle LightBuffer() const noexcept { return lights_.buffer; }
        TextureFootprint TextureMemory() const;
        void Cleanup(graphics::RenderBackend &);
        bool Available() const noexcept { return trace_pipeline_.IsValid(); }
        WorldIrradianceCache &State() noexcept { return state_; }
        RenderTarget *Target(WorldGiTarget) const noexcept;
        void Commit(bool accepted) noexcept { state_.Commit(accepted); }
        bool Record(WorldGiStage, graphics::RenderBackend &, FrameContext &, const RenderCamera &, Vector2f jitter,
            const ray_tracing::RayTracingSceneView &, const EnvironmentFrameBindings &,
            const RenderGraphPassContext &, const FullscreenPassResources &);
    private:
        WorldGiConstants Constants(const RenderCamera &, Vector2f, uint32_t width, uint32_t height) const;
        WorldIrradianceCache state_;
        graphics::RayTracingPipelineHandle trace_pipeline_{};
        std::array<graphics::PipelineHandle, 3> pipelines_{};
        std::array<std::unique_ptr<RenderTarget>, 2> irradiance_, distance_;
        std::unique_ptr<RenderTarget> rays_, query_;
        std::vector<graphics::DescriptorSetHandle> trace_bindings_;
        graphics::SamplerHandle sampler_{};
        graphics::StorageBufferBinding metadata_{}, lights_{};
    };
}
