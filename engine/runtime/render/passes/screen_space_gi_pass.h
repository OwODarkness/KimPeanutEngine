#pragma once
#include <array>
#include "graphics/backend/common/render_backend.h"
#include "render/render_target.h"
#include "render/gi/screen_space_gi.h"

namespace kpengine::render
{
    class FrameContext;
    class RenderCamera;
    class PreparedRenderAssetCatalog;
    class FullscreenPassResources;
    struct ScreenSpaceGiTraceInputs
    {
        const RenderTarget &gbuffer, &lighting, &output;
        std::array<const RenderTarget *, 4> depths;
        const RenderTarget *acceptance = nullptr, *world = nullptr;
    };
    struct ScreenSpaceGiFilterInputs
    {
        const RenderTarget &gbuffer, &depth, &raw, &source, &output;
    };
    class ScreenSpaceGiPass final
    {
    public:
        bool PrepareResources(graphics::RenderBackend &, const PreparedRenderAssetCatalog &, bool masked = false, bool world = false);
        void Cleanup(graphics::RenderBackend &);
        bool RecordTrace(FrameContext &, const RenderCamera &, Vector2f jitter,
            const ScreenSpaceGiTraceInputs &, const ScreenSpaceGiSettings &,
            const FullscreenPassResources &, graphics::CommandRecorder &);
        bool RecordFilter(FrameContext &, const RenderCamera &, Vector2f jitter,
            const ScreenSpaceGiFilterInputs &, uint32_t axis_or_resolve,
            const FullscreenPassResources &, graphics::CommandRecorder &);
        graphics::SamplerHandle Sampler() const noexcept { return sampler_; }
    private:
        graphics::PipelineHandle trace_pipeline_{}, masked_pipeline_{}, world_pipeline_{}, filter_pipeline_{};
        graphics::SamplerHandle sampler_{};
    };
}
