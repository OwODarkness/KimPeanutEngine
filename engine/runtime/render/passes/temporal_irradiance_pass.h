#pragma once

#include <array>
#include <memory>
#include "render/gi/temporal_irradiance.h"
#include "render/render_target.h"
#include "render/render_camera.h"
#include "graphics/backend/common/render_backend.h"

namespace kpengine::render
{
    class FrameContext;
    class PreparedRenderAssetCatalog;
    class FullscreenPassResources;
    class RenderCamera;

    struct TemporalIrradianceInputs
    {
        const RenderTarget &gbuffer, &depth, &raw, &history;
        const RenderTarget *filtered_history = nullptr;
    };

    class TemporalIrradiancePass final
    {
    public:
        static graphics::RenderTargetDesc DescribeHistory(uint32_t width, uint32_t height);
        bool PrepareResources(graphics::RenderBackend &, const PreparedRenderAssetCatalog &);
        bool EnsureHistoryTargets(graphics::RenderBackend &, uint32_t width, uint32_t height, bool filtered_feedback = false);
        void Cleanup(graphics::RenderBackend &);
        bool Record(FrameContext &, const RenderCamera &, const CameraData &previous,
            Vector2f current_jitter, Vector2f previous_jitter, const TemporalIrradianceInputs &,
            const FullscreenPassResources &, graphics::CommandRecorder &);
        RenderTarget *HistoryTarget(uint32_t index) noexcept { return index < 2 ? history_[index].get() : nullptr; }
        RenderTarget *FilteredHistoryTarget(uint32_t index) noexcept { return index < 2 ? filtered_history_[index].get() : nullptr; }
        uint64_t HistoryPayloadBytes() const noexcept;
        GiSubmittedHistory &State() noexcept { return state_; }
        const GiSubmittedHistory &State() const noexcept { return state_; }
    private:
        graphics::PipelineHandle pipeline_{};
        graphics::SamplerHandle sampler_{};
        std::array<std::unique_ptr<RenderTarget>, 2> history_;
        std::array<std::unique_ptr<RenderTarget>, 2> filtered_history_;
        GiSubmittedHistory state_;
    };
}
