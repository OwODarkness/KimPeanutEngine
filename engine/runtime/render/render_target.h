#ifndef KPENGINE_RUNTIME_RENDER_RENDER_TARGET_H
#define KPENGINE_RUNTIME_RENDER_RENDER_TARGET_H

#include <cstdint>
#include <memory>
#include <optional>

#include "graphics/backend/common/render_target.h"
#include "render/texture_footprint.h"

namespace kpengine::graphics
{
    class RenderBackend;
    class CommandRecorder;
}

namespace kpengine::render
{
    class RenderSystem;
    class DeferredRenderer;
    class RendererFrameTargets;
    class RenderGraphExecutor;
    class PathTracingPass;
    class TemporalAaPass;
    class TemporalIrradiancePass;

    // Render-module output target. Its RHI attachments remain private so editor,
    // gameplay, and other high-level modules never need Graphics handles.
    class RenderTarget
    {
    public:
        RenderTarget();
        ~RenderTarget();
        RenderTarget(const RenderTarget &) = delete;
        RenderTarget &operator=(const RenderTarget &) = delete;

        bool IsValid() const;
        uint32_t GetWidth() const;
        uint32_t GetHeight() const;
        graphics::RenderTargetHandle GetHandle() const;
        graphics::RenderTargetView GetView() const;
        uint32_t GetColorAttachmentCount() const;
        const graphics::RenderTargetDesc &GetDescription() const noexcept;
        TextureFootprint GetColorAttachmentFootprint(uint32_t index) const;
        TextureFootprint GetColorFootprint() const;
        TextureFootprint GetFootprint() const;
        graphics::TextureHandle GetColorAttachmentTexture(uint32_t index) const;
        graphics::TextureHandle GetDepthTexture() const;
        graphics::TextureHandle GetSampledDepthTexture() const;

    private:
        friend class RenderSystem;
        friend class DeferredRenderer;
        friend class RendererFrameTargets;
        friend class RenderGraphExecutor;
        friend class PathTracingPass;
        friend class TemporalAaPass;
        friend class TemporalIrradiancePass;
        friend class WaterTankPass;
        friend class ScreenProbeGatherPass;
        friend class WorldIrradiancePass;
        friend class AreaShadowPass;
        friend class ComputeIndirectFixture;
        friend class ShaderLab;
        friend class ClusterGpuSelection;

        void Initialize(graphics::RenderBackend &backend, const graphics::RenderTargetDesc &desc);
        // Wraps a target another owner allocated, such as one taken from the
        // transient pool. Cleanup drops the reference without destroying it.
        void Adopt(graphics::RenderBackend &backend, graphics::RenderTargetHandle handle,
                   const graphics::RenderTargetDesc &desc);
        void Cleanup();
        bool BeginRecording(graphics::CommandRecorder &recorder,
                            std::optional<graphics::RenderTargetLoadOp> color_load = std::nullopt) const;
        void EndRecording(graphics::CommandRecorder &recorder) const;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}

#endif
