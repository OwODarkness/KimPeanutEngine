#pragma once
#include "render/render_graph/pipeline_compiler.h"

namespace kpengine::render::cluster_gpu_detail
{
    const std::vector<graphics::DescriptorBindingDesc> &ComputeLayout(uint32_t stage);
    using StageRecorder = std::function<bool(uint32_t, uint32_t, const RenderGraphPassContext &)>;
    void RegisterPasses(NativePipelinePassCatalog &, StageRecorder);
    std::shared_ptr<const data::PipelineArtifact> Augment(std::shared_ptr<const data::PipelineArtifact>);
} // namespace kpengine::render::cluster_gpu_detail
