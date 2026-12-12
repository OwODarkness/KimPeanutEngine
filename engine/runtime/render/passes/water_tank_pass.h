#pragma once

#include <memory>

#include "graphics/backend/common/render_backend.h"
#include "physics/water_tank_simulation.h"
#include "render/render_target.h"

namespace kpengine::data { struct PipelineArtifact; }

namespace kpengine::render
{
    class FrameContext;
    class FullscreenPassResources;
    class PreparedRenderAssetCatalog;
    class RenderCamera;

    struct WaterSceneInputs
    {
        const RenderTarget &hdr;
        const RenderTarget &gbuffer;
    };

    class WaterTankPass final
    {
    public:
        static graphics::RenderTargetDesc DescribeState();
        bool PrepareResources(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets,
                              const data::PipelineArtifact &pipeline, bool volume = false);
        void Cleanup(graphics::RenderBackend &backend);
        void CommitSubmittedFrame(bool submitted) noexcept;

        RenderTarget *History() const noexcept { return history_.get(); }
        RenderTarget *Scratch() const noexcept { return scratch_.get(); }
        RenderTarget *Output() const noexcept { return output_.get(); }
        bool HistoryValid() const noexcept { return history_valid_; }
        double PendingTimeSeconds() const noexcept { return pending_.steps.back().time_seconds; }

        bool RecordStep(FrameContext &frame, const RenderTarget &state,
                        const FullscreenPassResources &fullscreen, graphics::CommandRecorder &recorder,
                        bool second, uint32_t freeze_frame = 0);
        bool RecordSurface(FrameContext &frame, const RenderTarget &state,
                           const FullscreenPassResources &fullscreen, graphics::CommandRecorder &recorder,
                           const RenderTarget &target, const RenderCamera &camera,
                           const WaterSceneInputs *scene = nullptr);

    private:
        enum class Stage { Idle, Predicted, Integrated, Presented };

        graphics::PipelineHandle step_{};
        graphics::PipelineHandle surface_{};
        bool volume_ = false;
        // Both substeps leave the last accepted state untouched until submission.
        std::unique_ptr<RenderTarget> history_, scratch_, output_;
        Stage stage_ = Stage::Idle;
        bool history_valid_ = false;
        physics::WaterTankSimulation simulation_;
        physics::WaterFrame pending_{};
    };
}
