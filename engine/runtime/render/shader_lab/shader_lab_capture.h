#pragma once

#include "graphics/backend/common/render_target_readback.h"
#include <array>
#include <string>

namespace kpengine::render
{
    struct CompiledPipeline;
    class RenderGraphBindings;
    class RenderGraphExecutor;
    struct RenderGraphObservationFrame;

    // Resolved handles are valid only for enqueue on the current recording frame.
    struct ShaderLabCapture
    {
        static constexpr auto filter_id = "raster/ssao/ssao_filter";
        static constexpr auto compose_id = "raster/lighting/compose";

        static std::string Selection(const RenderGraphObservationFrame *frame, bool gi, bool recording = false);
        bool Resolve(const CompiledPipeline &pipeline, const RenderGraphBindings &bindings,
                     const RenderGraphExecutor &executor, bool gi, std::string &error);

        uint32_t width{}, height{}, count{};
        std::array<graphics::RenderTargetReadbackRequest, 4> reads{};
    };
}
