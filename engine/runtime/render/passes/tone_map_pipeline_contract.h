#pragma once

#include "render/render_graph/pipeline_compiler.h"

namespace kpengine::render
{
    // Validation metadata only until ToneMapPass's fixed-role bindings migrate.
    NativePipelinePassContract DescribeToneMapPipelineContract();
}
