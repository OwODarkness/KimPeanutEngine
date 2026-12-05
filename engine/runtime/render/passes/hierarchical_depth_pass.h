#pragma once
#include "graphics/backend/common/render_backend.h"
#include "render/render_target.h"

namespace kpengine::render
{
    class FrameContext;
    class RenderCamera;
    class PreparedRenderAssetCatalog;
    class FullscreenPassResources;
    class HierarchicalDepthPass final
    {
    public:
        bool PrepareResources(graphics::RenderBackend &, const PreparedRenderAssetCatalog &);
        void Cleanup(graphics::RenderBackend &);
        graphics::SamplerHandle Sampler() const noexcept { return sampler_; }
        bool Record(FrameContext &, const RenderCamera &, const RenderTarget &source,
                    const RenderTarget &output, const FullscreenPassResources &,
                    graphics::CommandRecorder &, bool initialize);
    private:
        graphics::PipelineHandle pipeline_{};
        graphics::SamplerHandle sampler_{};
    };
}
