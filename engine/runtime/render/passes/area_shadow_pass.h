#pragma once

#include <array>
#include <memory>
#include <optional>
#include <span>
#include "render/gi/temporal_irradiance.h"
#include "render/light/light_gpu_data.h"
#include "render/render_camera.h"
#include "render/render_target.h"
#include "graphics/backend/common/render_backend.h"

namespace kpengine::data { struct PipelineDocument; }

namespace kpengine::render
{
    class FrameContext;
    class PreparedRenderAssetCatalog;
    class FullscreenPassResources;

    struct AreaShadowInputs
    {
        const RenderTarget &gbuffer, &depth;
        graphics::AccelerationStructureHandle tlas;
    };

    class AreaShadowPass final
    {
    public:
        static bool Available(const graphics::GraphicsCapabilities &);
        static bool Requested(const data::PipelineDocument &);
        static std::optional<LightGpuData> SelectLight(std::span<const Light>);
        static graphics::RenderTargetDesc Describe(bool history, uint32_t width, uint32_t height);
        static uint64_t PayloadBytes(uint32_t width, uint32_t height) noexcept;
        void SetLight(std::optional<LightGpuData> light) noexcept { light_ = std::move(light); }
        bool HasLight() const noexcept { return light_.has_value(); }
        void SetReference(bool reference) noexcept
        {
            if (reference_ != reference) state_.Invalidate(GiHistoryReset::Settings);
            reference_ = reference;
        }
        uint32_t TraceSamples() const noexcept { return reference_ ? 64u : 16u; }
        void BeginFrame(GiSceneRevision revision, bool camera_valid) noexcept;
        void Disable() noexcept { state_.Invalidate(GiHistoryReset::Disabled); }
        bool PrepareResources(graphics::RenderBackend &, const PreparedRenderAssetCatalog &);
        bool EnsureTargets(graphics::RenderBackend &, uint32_t width, uint32_t height);
        bool Record(bool trace, FrameContext &, const RenderCamera &, const CameraData &previous,
                    Vector2f jitter, Vector2f previous_jitter, const AreaShadowInputs &,
                    const FullscreenPassResources &, graphics::CommandRecorder &);
        void Commit(bool accepted) noexcept { state_.Commit(accepted); }
        void Cleanup(graphics::RenderBackend &);
        RenderTarget *Raw() const noexcept { return raw_.get(); }
        RenderTarget *History(bool read) const noexcept
        { return history_[read ? state_.ReadIndex() : state_.WriteIndex()].get(); }
        const GiSubmittedHistory &State() const noexcept { return state_; }
        GiSubmittedHistory &State() noexcept { return state_; }
    private:
        std::optional<LightGpuData> light_;
        GiSubmittedHistory state_;
        uint64_t geometry_revision_ = 0;
        bool reference_ = false;
        graphics::SamplerHandle sampler_{};
        std::array<graphics::PipelineHandle, 2> pipelines_{};
        std::unique_ptr<RenderTarget> raw_;
        std::array<std::unique_ptr<RenderTarget>, 2> history_;
    };
}
