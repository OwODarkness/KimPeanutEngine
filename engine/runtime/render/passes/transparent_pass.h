#pragma once

#include "render/passes/scene_draw_recorder.h"

namespace kpengine::data { struct PipelineArtifact; }

namespace kpengine::render
{
    class FullscreenPassResources;
    class PreparedRenderAssetCatalog;
    class RenderCamera;
    class RenderTarget;

    class TransparentPass final
    {
    public:
        TransparentPass() = default;
        TransparentPass(const TransparentPass &) = delete;
        TransparentPass &operator=(const TransparentPass &) = delete;

        bool PrepareResources(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets,
                              const data::PipelineArtifact &pipeline);
        void Cleanup(graphics::RenderBackend &backend);
        SceneDrawRecordResult Record(FrameContext &frame, const RenderCamera &camera, Vector2f jitter,
                                     const RenderTarget &gbuffer, const FullscreenPassResources &fullscreen,
                                     SceneDrawRecorder &draws, MaterialSystem &materials,
                                     const RenderResourceResolver &resolver, graphics::CommandRecorder &recorder) const;

    private:
        graphics::PipelineHandle cull_back_{};
        graphics::PipelineHandle cull_front_{};
        graphics::PipelineHandle double_sided_{};
    };
}
