#include "render_system.h"
#include "pipeline_activation.h"
#include "deferred_renderer.h"
#include "graphics/backend/common/render_backend.h"
#include "graphics/backend/common/command_recorder.h"

namespace kpengine::render
{
    std::string RenderSystem::ExecutePipelineTransaction(std::string_view request,
        std::shared_ptr<const data::PipelineArtifact> candidate)
    {
        // The controller's lifetime spans scene promotions; its queue is thread safe.
        return pipeline_activation_->Execute(request, std::move(candidate));
    }

    const DeferredRenderer *RenderSystem::GetPresentationRenderer() const
    { return pipeline_activation_->Presentation(deferred_renderer_.get()); }

    bool RenderSystem::RecordRetainedPresentation(const std::function<void()> &record)
    {
        const auto *accepted = GetPresentationRenderer();
        auto *recorder = backend_->GetCommandRecorder();
        if (!accepted || !recorder || (!shader_lab_frame_ && accepted == deferred_renderer_.get())) return false;
        const auto scene = accepted->GetCaptureTarget(CaptureView::SceneColor);
        const auto debug = accepted->GetCaptureTarget(debug_view_);
        for (const auto target : {scene, debug})
            if (target.IsValid() && !recorder->RequireRenderTargetUsage(target, graphics::ResourceUsage::Sampled,
                {}, graphics::ResourcePipelineStage::FragmentShader)) return false;
        try { record(); return true; }
        catch (...) { return false; }
    }

    void RenderSystem::PreparePipelineTransaction(const RenderSceneFrameInput &input)
    {
        const auto *previous = deferred_renderer_.get();
        const auto &target = deferred_renderer_->GetSceneRenderTarget();
        const graphics::Extent2D extent{target.GetWidth(), target.GetHeight()};
        pipeline_activation_->BeginFrame(deferred_renderer_, *backend_, extent, pipeline_environment_epoch_,
            [&](std::shared_ptr<const data::PipelineArtifact> artifact, std::string &diagnostic) {
                auto renderer = std::make_unique<DeferredRenderer>();
                const auto result = renderer->Initialize({*backend_, *resource_resolver_, *material_system_,
                    *prepared_assets_, ray_tracing_enabled_, path_tracing_enabled_, prepared_assets_->GetSelectedPipeline(),
                    renderer_context_id_, std::move(artifact)}, extent.width, extent.height);
                if (!result) { diagnostic = result.diagnostic; return std::unique_ptr<DeferredRenderer>{}; }
                {
                    std::lock_guard lock(request_mutex_);
                    renderer->SetPathTraceSettings(requested_path_trace_settings_);
                    renderer->SetScreenSpaceAoSettings(requested_screen_space_ao_settings_);
                    renderer->SetTemporalAaSettings(requested_temporal_aa_settings_);
                    renderer->SetHeightFogSettings(requested_height_fog_settings_);
                }
                if (!renderer->PrepareFrame(input))
                {
                    diagnostic = "candidate resource/history/AS preflight failed";
                    renderer->Cleanup(true); return std::unique_ptr<DeferredRenderer>{};
                }
                return renderer;
            });
        if (previous != deferred_renderer_.get())
        {
            path_tracing_available_.store(deferred_renderer_->IsPathTracingAvailable(), std::memory_order_release);
            for (auto &frame : frame_contexts_) frame.InvalidateTextureBindings();
            std::lock_guard lock(request_mutex_);
            deferred_renderer_->SetPathTraceSettings(requested_path_trace_settings_);
            deferred_renderer_->SetScreenSpaceAoSettings(requested_screen_space_ao_settings_);
            deferred_renderer_->SetTemporalAaSettings(requested_temporal_aa_settings_);
            deferred_renderer_->SetHeightFogSettings(requested_height_fog_settings_);
        }
    }
}
