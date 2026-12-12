#include "animation_viewer_host.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include "config/path.h"
#include "editor/ui/host/editor_ui_host.h"
#include "editor/viewer_ui.h"
#include "editor_ui/ui_backend.h"
#include "graphics/backend/common/render_backend.h"
#include "render/animation_renderer.h"
#include "render/frame_context.h"
#include "render/render_capture_service_internal.h"
#include "runtime/engine.h"
#include "screenshot/runtime_screenshot_service.h"
#include "screenshot/screenshot_command_provider.h"
#include "viewer_state.h"
#include "window/window_system.h"

namespace kpengine::animation
{
    namespace
    {
        using Clock = std::chrono::steady_clock;
        const auto kPreview = editor::ui::StableUiImageId("animation.preview.image");

        class AnimationViewerHost final : public runtime::IApplicationHost
        {
        public:
            AnimationViewerHost(std::string path, bool vsync)
                : source_(std::move(path)), vsync_(vsync) {}

            const char *Name() const noexcept override { return "animation-viewer"; }
            WindowSystem *GetHostWindow() noexcept override { return window_.get(); }
            bool ShouldClose() const noexcept override { return window_ && window_->ShouldClose(); }
            bool Tick(float, std::string &) override { return true; }
            bool Initialize(runtime::Engine &engine, std::string &diagnostic) override;
            bool RegisterHostCommands(runtime::command::CommandRegistry &registry,
                                      std::string &diagnostic) override;
            bool RecordFrame(std::string &diagnostic) override;
            void ShutdownRenderThread() noexcept override;
            void Shutdown() noexcept override { ShutdownRenderThread(); }

        private:
            void CompleteCapture();
            void ApplyImport();

            std::string source_;
            bool vsync_;
            bool backend_ready_ = false;
            std::unique_ptr<WindowSystem> window_;
            std::unique_ptr<graphics::RenderBackend> backend_;
            std::vector<std::unique_ptr<render::FrameContext>> frames_;
            AnimationRenderer renderer_;
            editor::EditorUiHost ui_;
            ViewerState state_;
            ViewerUI panels_;
            Clock::time_point last_frame_;
            std::uint64_t frame_number_ = 0;
            float elapsed_ = 0;
            render::RenderCaptureService capture_;
            runtime::RuntimeScreenshotService screenshots_{capture_};
            runtime::command::CommandRegistration window_capture_;
        };

        bool AnimationViewerHost::Initialize(runtime::Engine &engine, std::string &diagnostic)
        {
            const auto api = engine.GetGraphicsAPI();
            window_ = WindowSystem::CreateWindowSystem(WindowAPIType::WINDOW_API_GLFW);
            if (!window_ || !window_->Initialize({1280, 800, "KimPeanut Animation Viewer", api, vsync_}))
            {
                diagnostic = "Could not initialize the animation viewer window";
                return false;
            }
            backend_ = graphics::RenderBackend::CreateGraphicsBackEnd(api);
            if (!backend_)
            {
                diagnostic = "Animation viewer graphics backend is unavailable";
                return false;
            }
            backend_->BindWindowResize(window_->resize_event_dispatcher_);
            backend_->Initialize(window_->GetNativeHandle());
            backend_ready_ = true;
            for (unsigned i = 0; i < std::max(1u, backend_->GetFramesInFlight()); ++i)
            {
                auto &frame = frames_.emplace_back(std::make_unique<render::FrameContext>());
                frame->Initialize(*backend_, 4u * 1024u * 1024u);
            }
            if (!renderer_.Initialize(*backend_, diagnostic))
                return false;
            editor::EditorUiHostInitInfo info;
            info.window = window_->GetNativeHandle();
            info.presentation_bridge = backend_->GetEditorPresentationBridge();
            ui_.Initialize(info);
            state_.Open(source_.empty() ? GetAssetDirectory() + "animation/beacon.gltf" : source_);
            last_frame_ = Clock::now();
            return true;
        }

        bool AnimationViewerHost::RegisterHostCommands(runtime::command::CommandRegistry &registry,
                                                       std::string &diagnostic)
        {
            auto result = runtime::RegisterWindowScreenshotCommand(
                registry, runtime::MakeWindowScreenshotSubmit([this] { return &screenshots_; }));
            if (!result.IsSuccess())
            {
                diagnostic = result.diagnostic;
                return false;
            }
            window_capture_ = std::move(result.registration);
            return true;
        }

        void AnimationViewerHost::ApplyImport()
        {
            auto next = state_.PollImport();
            if (!next)
                return;
            if (renderer_.UploadModel(*next, state_.error))
            {
                state_.Publish(std::move(next));
                last_frame_ = Clock::now();
            }
        }

        bool AnimationViewerHost::RecordFrame(std::string &diagnostic)
        {
            window_->PollEvents();
            if (ShouldClose())
                return true;
            ApplyImport();
            backend_->BeginFrame();
            const auto extent = backend_->GetRenderExtent();
            auto *recorder = backend_->GetCommandRecorder();
            if (!recorder || !extent.width || !extent.height)
            {
                backend_->EndFrame();
                return true;
            }
            const auto now = Clock::now();
            const float delta = std::min(0.1f, std::chrono::duration<float>(now - last_frame_).count());
            last_frame_ = now;
            elapsed_ += delta;
            const auto vp = state_.Update(delta);
            const auto slot = backend_->GetCurrentFrameIndex() % static_cast<unsigned>(frames_.size());
            auto &frame = *frames_[slot];
            frame.Begin(slot, {frame_number_++, elapsed_, delta}, extent);
            bool ok = renderer_.Record(frame, *recorder, state_.pose, vp, diagnostic, state_.weight_bone);
            if (ok)
            {
                ok = ui_.RegisterRenderTargetImage(kPreview, renderer_.GetOutputView()) &&
                     ui_.RenderFrame([this](editor::ui::UiContext &ui) {
                         panels_.Draw(ui, state_, kPreview);
                     });
                if (!ok)
                    diagnostic = "Could not present the animation editor";
            }
            frame.End();
            backend_->EndFrame();
            CompleteCapture();
            if (backend_->GetGraphicsAPI() == GraphicsAPIType::GRAPHICS_API_OPENGL)
                window_->SwapBuffers();
            return ok;
        }

        void AnimationViewerHost::CompleteCapture()
        {
            if (!capture_.HasPendingWindowCapture())
                return;
            try
            {
                auto pixels = window_->CaptureWindow();
                render::CaptureResult result{};
                result.status = pixels.IsSuccess() ? render::CaptureResultStatus::Captured
                                                   : render::CaptureResultStatus::Unavailable;
                result.image.width = pixels.width;
                result.image.height = pixels.height;
                result.image.rgba8_pixels = std::move(pixels.rgba8_pixels);
                result.diagnostic = std::move(pixels.diagnostic);
                capture_.CompletePendingWindowCapture(std::move(result));
            }
            catch (const std::exception &e)
            {
                capture_.FailPendingCapture(e.what());
            }
        }

        void AnimationViewerHost::ShutdownRenderThread() noexcept
        {
            window_capture_ = {};
            if (backend_ready_)
                backend_->WaitIdle();
            ui_.Close();
            for (auto &frame : frames_)
                frame->Cleanup();
            frames_.clear();
            renderer_.Cleanup();
            if (backend_ready_)
                backend_->Cleanup();
            backend_ready_ = false;
            backend_.reset();
            if (window_)
                window_->Cleanup();
            window_.reset();
        }
    }

    std::unique_ptr<runtime::IApplicationHost> CreateAnimationViewer(std::string path, bool vsync)
    {
        return std::make_unique<AnimationViewerHost>(std::move(path), vsync);
    }
}
