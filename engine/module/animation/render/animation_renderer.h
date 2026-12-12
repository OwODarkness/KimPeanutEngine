#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "graphics/backend/common/render_target.h"
#include "math/math_header.h"

namespace kpengine::graphics
{
    class CommandRecorder;
    class RenderBackend;
}

namespace kpengine::render
{
    class FrameContext;
}

namespace kpengine::animation
{
    struct Model;
    struct Pose;

    // Render-thread owner of the preview target and immutable model buffers.
    // The backend outlives this renderer. FrameContext owns transient bindings.
    class AnimationRenderer final
    {
    public:
        AnimationRenderer();
        ~AnimationRenderer();
        AnimationRenderer(const AnimationRenderer &) = delete;
        AnimationRenderer &operator=(const AnimationRenderer &) = delete;

        bool Initialize(graphics::RenderBackend &backend, std::string &diagnostic);
        bool UploadModel(const Model &model, std::string &diagnostic);
        graphics::RenderTargetView GetOutputView() const noexcept { return view_; }
        bool Record(render::FrameContext &frame, graphics::CommandRecorder &recorder,
                    const Pose &pose, const Matrix4f &view_projection,
                    std::string &diagnostic, int weight_bone = -1);
        void Cleanup() noexcept;

    private:
        struct ResidentModel;
        std::unique_ptr<ResidentModel> model_;
        graphics::RenderBackend *backend_ = nullptr;
        graphics::PipelineHandle pipeline_{};
        graphics::SamplerHandle sampler_{};
        graphics::RenderTargetHandle target_{};
        graphics::RenderTargetView view_{};
    };
}
