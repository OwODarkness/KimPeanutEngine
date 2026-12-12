#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace kpengine::graphics
{
    class RenderBackend;
    struct GpuProfileTiming;
}

namespace kpengine::render
{
    class FrameContext;
    class PreparedRenderAssetCatalog;
    class RenderGraphBindings;
    class RenderGraphExecutor;
    struct CompiledPipeline;
    struct RenderGraphObservationFrame;

    class ShaderLab final
    {
    public:
        ShaderLab();
        ~ShaderLab();

        // Commands exchange copied requests/reports. GPU work stays on the rendering thread.
        std::string Execute(std::string_view operation, std::string_view arguments,
                            const RenderGraphObservationFrame *live);
        bool HasWork() const;
        bool BeginFrame(graphics::RenderBackend &backend, const PreparedRenderAssetCatalog &assets,
                        uint64_t epoch, bool trial, bool capture_pending);
        bool CaptureRequested() const;
        void Capture(graphics::RenderBackend &backend, const CompiledPipeline &pipeline,
                     const RenderGraphBindings &bindings, const RenderGraphExecutor &executor);
        void Record(graphics::RenderBackend &backend, FrameContext &frame);
        void Submitted(uint64_t serial, bool accepted);
        void ConsumeTimings(std::vector<graphics::GpuProfileTiming> &timings);
        void Cleanup(graphics::RenderBackend &backend);

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
