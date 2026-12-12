#pragma once

#include "data/pipeline_declaration.h"
#include "graphics/backend/common/render_target.h"
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace kpengine::graphics { class RenderBackend; struct Extent2D; }
namespace kpengine::render
{
    class DeferredRenderer;
    struct RenderProfileSnapshot;

    // Execute is thread safe; frame/lifecycle operations belong to the recording thread.
    // Owns isolated candidate/rollback generations; frame orchestration stays in RenderSystem.
    class PipelineActivation final
    {
    public:
        using Factory = std::function<std::unique_ptr<DeferredRenderer>(
            std::shared_ptr<const data::PipelineArtifact>, std::string &)>;
        PipelineActivation();
        ~PipelineActivation();
        void Initialize(uint64_t context, std::shared_ptr<const data::PipelineArtifact> active);
        std::string Execute(std::string_view request, std::shared_ptr<const data::PipelineArtifact> candidate);
        void BeginFrame(std::unique_ptr<DeferredRenderer> &active, graphics::RenderBackend &,
                        graphics::Extent2D extent, uint64_t epoch, const Factory &);
        void CompleteFrame(std::unique_ptr<DeferredRenderer> &active, bool recorded,
                           bool submitted, uint64_t serial, const RenderProfileSnapshot &,
                           std::optional<uint64_t> environment_epoch = {});
        const DeferredRenderer *Presentation(const DeferredRenderer *active) const;
        void MarkPresentationSubmitted(uint64_t serial);
        bool IsTrial() const;
        void InvalidateRetainedTextureBindings();
        void Shutdown();
    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
