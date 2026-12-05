#pragma once

#include <array>
#include <memory>
#include "render/gi/screen_probe_gather.h"
#include "render/gi/screen_trace_constants.h"
#include "render/gi/screen_space_gi.h"

namespace kpengine::render
{
    class FrameContext;
    class PreparedRenderAssetCatalog;
    class FullscreenPassResources;
    struct ScreenProbeInputs
    {
        const RenderTarget *gbuffer = nullptr, *lighting = nullptr;
        std::array<const RenderTarget *, 4> depths{};
        const RenderTarget *anchors = nullptr, *radiance = nullptr, *filtered = nullptr;
        const RenderTarget *coefficients = nullptr, *raw = nullptr, *output = nullptr;
        const RenderTarget *world = nullptr;
    };
    class ScreenProbeGatherPass final
    {
    public:
        static graphics::RenderTargetDesc DescribeTarget(ScreenProbeTarget, uint32_t width, uint32_t height);
        bool PrepareResources(graphics::RenderBackend &, const PreparedRenderAssetCatalog &, bool world = false);
        bool EnsureTargets(graphics::RenderBackend &, uint32_t width, uint32_t height);
        void Cleanup(graphics::RenderBackend &);
        bool Record(ScreenProbeStage, FrameContext &, const RenderCamera &, Vector2f jitter,
            const ScreenProbeInputs &, const ScreenSpaceGiSettings &, const FullscreenPassResources &,
            graphics::CommandRecorder &);
        RenderTarget *Target(ScreenProbeTarget kind) noexcept { return targets_[static_cast<size_t>(kind)].get(); }
    private:
        std::array<std::unique_ptr<RenderTarget>, static_cast<size_t>(ScreenProbeTarget::Count)> targets_;
        std::array<graphics::PipelineHandle, static_cast<size_t>(ScreenProbeStage::Count)> pipelines_{};
        graphics::PipelineHandle world_gather_{};
        graphics::SamplerHandle sampler_{};
        ScreenProbeDirections directions_{};
        uint32_t phase_ = UINT32_MAX;
        ScreenProbeLayout layout_{};
    };
}
