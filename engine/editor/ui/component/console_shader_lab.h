#pragma once

#include "runtime/render/shader_lab/shader_lab.h"

namespace kpengine::editor
{
    namespace ui { class UiContext; }

    class ConsoleShaderLab final
    {
    public:
        void Draw(ui::UiContext &context, const render::ShaderLabProgress &progress);

    private:
        void ReadEvidence(const render::ShaderLabExperimentSummary &entry);
        std::uint64_t pinned_ = 0;
        std::shared_ptr<const std::string> report_;
        std::string result_;
        std::string detail_;
        bool copied_ = false;
    };
}
