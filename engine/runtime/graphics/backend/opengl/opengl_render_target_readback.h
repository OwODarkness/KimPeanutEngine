#ifndef KPENGINE_RUNTIME_GRAPHICS_OPENGL_RENDER_TARGET_READBACK_H
#define KPENGINE_RUNTIME_GRAPHICS_OPENGL_RENDER_TARGET_READBACK_H

#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include <glad/glad.h>

#include "common/render_target_readback.h"

namespace kpengine::graphics
{
    // Native source the backend resolves for a readback request. The backend owns
    // render-target bookkeeping; this value is all the readback needs to collect.
    struct OpenglRenderTargetReadbackSource
    {
        GLuint image = 0;
        uint32_t width = 0;
        uint32_t height = 0;

        bool IsValid() const { return image != 0 && width != 0 && height != 0; }
    };

    // Native planes are copied to pack buffers under the frame's submission fence.
    class OpenglRenderTargetReadback final : public IRenderTargetReadback
    {
    public:
        explicit OpenglRenderTargetReadback(
            std::function<OpenglRenderTargetReadbackSource(const RenderTargetReadbackRequest &)> resolve_source,
            std::function<uint64_t()> completed_serial);

        bool EnqueueRenderTargetReadback(RenderTargetReadbackRequest request,
                                         RenderTargetReadbackCallback on_completed) override;
        void SubmitNativeReadbacks(uint64_t submission_serial);
        void CollectCompletedReadbacks() override;
        void CancelTarget(RenderTargetHandle target, std::string diagnostic);
        void DrainPendingReadbacks(std::string diagnostic) override;

    private:
        struct PendingReadback
        {
            RenderTargetReadbackRequest request;
            RenderTargetReadbackCallback on_completed;
            GLuint staging = 0;
            uint64_t submission_serial = 0;
            uint32_t width = 0;
            uint32_t height = 0;
        };

        void CompleteCancelled(std::vector<PendingReadback> pending, const std::string &diagnostic);

        std::function<OpenglRenderTargetReadbackSource(const RenderTargetReadbackRequest &)> resolve_source_;
        std::function<uint64_t()> completed_serial_;
        std::mutex mutex_;
        std::vector<PendingReadback> queued_;
    };
}

#endif
