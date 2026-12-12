#pragma once

#include <nlohmann/json_fwd.hpp>

namespace kpengine::render
{
    struct RenderGraphObservationFrame;

    // Describes evidence from one published frame, independent of pipeline defaults.
    nlohmann::json DescribeRenderCapabilities(const RenderGraphObservationFrame *frame);
}
