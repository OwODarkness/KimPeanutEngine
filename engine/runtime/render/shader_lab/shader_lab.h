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

    struct ShaderLabExperimentSummary
    {
        uint64_t experiment{}, fixture{};
        std::string operation, initiator, state, case_id, candidate, policy, verdict, reason;
        bool terminal{}, has_passed{}, passed{};
        double elapsed_ms{};
        std::shared_ptr<const std::string> report_json;
    };

    struct ShaderLabProgress
    {
        uint64_t revision{}, experiment{}, fixture{};
        bool busy{}, waiting_gpu{};
        std::string operation, phase = "idle", arm;
        // One-based step or arm, with submitted draw counts for this arm only.
        uint32_t step{}, steps{}, warmup{}, warmup_total{}, measured{}, measured_total{};
        // Oldest first. Empty until the first accepted experiment.
        std::shared_ptr<const std::vector<ShaderLabExperimentSummary>> history;
    };

    class ShaderLab final
    {
    public:
        ShaderLab();
        ~ShaderLab();

        // Commands exchange copied requests/reports. GPU work stays on the rendering thread.
        std::string Execute(std::string_view operation, std::string_view arguments,
                            const RenderGraphObservationFrame *live);
        ShaderLabProgress GetProgress() const;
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
