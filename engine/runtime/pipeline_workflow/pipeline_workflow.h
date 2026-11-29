#pragma once

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include "render/render_graph/pipeline_compiler.h"

namespace kpengine::runtime
{
    struct PipelineWorkflowOptions
    {
        std::string source_root, storage_root, executable_identity;
        std::function<std::string(std::string_view)> diagnostic_key;
    };

    class PipelineWorkflow final
    {
    public:
        explicit PipelineWorkflow(PipelineWorkflowOptions options = {});
        PipelineWorkflow(PipelineWorkflowOptions options, render::NativePipelinePassCatalog catalog);
        ~PipelineWorkflow();
        PipelineWorkflow(const PipelineWorkflow &) = delete;
        PipelineWorkflow &operator=(const PipelineWorkflow &) = delete;
        std::string Execute(std::string_view request);
    private:
        class Impl;
        std::unique_ptr<Impl> impl_;
    };
}
