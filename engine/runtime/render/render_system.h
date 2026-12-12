#include "render_graph/render_graph_observation.h"
#ifndef KPENGINE_RUNTIME_RENDER_RENDER_SYSTEM_H
#define KPENGINE_RUNTIME_RENDER_RENDER_SYSTEM_H

#include <atomic>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include <chrono>

#include "base/event.h"
#include "base/type.h"
#include "delegate/event_dispatcher.h"
#include "graphics/backend/common/api.h"
#include "screen_space_ao_settings.h"
#include "temporal_aa_settings.h"
#include "height_fog_settings.h"
#include "frame_context.h"
#include "render/material/material_system.h"
#include "render/render_capture_service.h"
#include "render_resource.h"
#include "prepared_render_asset_catalog.h"
#include "render_scene_coordinator.h"
#include "render_profile.h"
#include "path_trace_probe_mode.h"
#include "path_trace_settings.h"
#include "cluster_geometry/compute_indirect_fixture.h"
#include "shader_lab/shader_lab.h"
#include "cluster_geometry/cluster_residency.h"
#include "cluster_geometry/cluster_gpu_selection.h"
#include "platform/gpu_stats_sampler.h"

namespace kpengine::graphics
{
    class RenderBackend;
    class IEditorPresentationBridge;
}

namespace kpengine::runtime
{
    class RuntimeContext;
}

namespace kpengine::render
{
    class RenderResourceResolver;
    class RenderCaptureService;
    class DeferredRenderer;
    class PipelineActivation;

    enum class RenderSystemLifecycleState : uint8_t
    {
        Uninitialized,
        PresentationReady,
        Ready,
        FrameActive,
        ShutDown,
    };

    enum class DebugViewConsumer : uint8_t
    {
        EditorDebugViewer,
        RuntimeTooling,
        Count,
    };

    struct RenderSystemInitResult
    {
        bool success = false;
        std::string diagnostic;

        explicit operator bool() const { return success; }
    };

    enum class PreparedAssetsUpdateStatus : std::uint8_t
    {
        Unknown,
        Pending,
        Applied,
        Failed,
        Superseded,
    };

    struct PreparedAssetsUpdateResult
    {
        PreparedAssetsUpdateStatus status = PreparedAssetsUpdateStatus::Unknown;
        std::string diagnostic;
    };

    using RenderBackendFactory =
        std::function<std::unique_ptr<graphics::RenderBackend>(GraphicsAPIType)>;

    struct RenderSystemInitInfo
    {
        GraphicsAPIType api_type = GraphicsAPIType::GRAPHICS_API_UNKNOW;
        bool ray_tracing_enabled = true;
        PathTraceSettings path_trace_settings{};
        ScreenSpaceAoSettings screen_space_ao_settings{};
        HeightFogSettings height_fog_settings{};
        TemporalAaSettings temporal_aa_settings{};
        WindowHandle native_window = nullptr;
        EventDispatcher<ResizeEvent> *resize_dispatcher = nullptr;
        std::shared_ptr<const PreparedRenderAssetCatalog> prepared_assets;
        RenderBackendFactory backend_factory;
        // Runtime supplies the window-layer capture operation. RenderSystem
        // invokes it at the backend's final presentation boundary.
        std::function<CaptureResult()> window_capture;
    };

    enum class RenderSettingsApplyOutcome : uint8_t
    {
        Applied,
        Superseded,
        Cancelled,
    };

    template <typename TSettings>
    struct RenderSettingsApplyResult
    {
        RenderSettingsApplyOutcome outcome = RenderSettingsApplyOutcome::Cancelled;
        TSettings active_settings{};
    };

    using PathTraceSettingsApplyOutcome = RenderSettingsApplyOutcome;
    using PathTraceSettingsApplyResult = RenderSettingsApplyResult<PathTraceSettings>;
    using ScreenSpaceAoSettingsApplyResult = RenderSettingsApplyResult<ScreenSpaceAoSettings>;
    using HeightFogSettingsApplyResult = RenderSettingsApplyResult<HeightFogSettings>;
    using TemporalAaSettingsApplyResult = RenderSettingsApplyResult<TemporalAaSettings>;

    // The render-module facade. It owns frame/lifecycle orchestration while
    // RenderSceneCoordinator owns Gameplay source inboxes and scene policy.
    class RenderSystem
    {
    public:
        RenderSystem();
        ~RenderSystem();
        RenderSystem(const RenderSystem &) = delete;
        RenderSystem &operator=(const RenderSystem &) = delete;
        RenderSystem(RenderSystem &&) = delete;
        RenderSystem &operator=(RenderSystem &&) = delete;

        RenderSystemInitResult Initialize(const RenderSystemInitInfo &info);
        RenderSystemInitResult InitializePresentation(const RenderSystemInitInfo &info);
        RenderSystemInitResult PromoteToScene(
            std::shared_ptr<const PreparedRenderAssetCatalog> prepared_assets);
        uint64_t QueuePreparedAssetsUpdate(
            std::shared_ptr<const PreparedRenderAssetCatalog> prepared_assets);
        std::string ExecutePipelineTransaction(std::string_view request,
            std::shared_ptr<const data::PipelineArtifact> candidate = {});
        // Publishes CPU shader artifacts to Editor presentation at a frame
        // boundary without promoting the scene renderer.
        void QueueEditorPresentationAssets(
            std::shared_ptr<const PreparedRenderAssetCatalog> prepared_assets);
        uint64_t GetAppliedPreparedAssetsUpdate() const noexcept
        { return applied_catalog_update_.load(std::memory_order_acquire); }
        PreparedAssetsUpdateResult GetPreparedAssetsUpdateResult(uint64_t serial) const;
        // Safe to call repeatedly; the first call retires all owned state.
        void Shutdown();

        RenderSystemLifecycleState GetLifecycleState() const { return lifecycle_state_; }
        const std::string &GetLastDiagnostic() const { return last_diagnostic_; }
        // Asset startup uses this API-neutral result to choose exactly one
        // material texture profile before resolving Material dependencies.
        bool SupportsCompleteBlockCompressedTextureProfile() const noexcept;

        // Split frame bracket for the editor: scene work is recorded first, then
        // the API-specific editor renderer composites before submission/present.
        bool BeginFrame(float delta_time);
        bool EndFrame();
        // Runtime calls this after an external window-system swap (OpenGL).
        // Vulkan reports present time from its backend EndFrame bracket.
        void RecordPresentationTime(double milliseconds);
        // Completes a pending EngineWindow capture at the presentation
        // boundary. Must be called by the render thread that owns the window
        // and graphics API.
        bool CompletePendingWindowCapture();
        // The editor owns ImGui frame construction, but RenderSystem owns when
        // that external work runs: after ScenePass and before presentation.
        bool ExecuteEditorCompositePass(const std::function<void()> &record_pass);

        graphics::RenderTargetView GetSceneRenderTargetView() const;
        std::optional<spatial::Ray> BuildSceneRay(float ndc_x, float ndc_y,
                                                  float viewport_aspect) const;
        // Tooling projection helper. The returned coordinates are NDC and the
        // camera remains private to Render; Editor converts NDC to its image rect.
        std::optional<Vector3f> ProjectScenePoint(const Vector3f &world_point,
                                                  float viewport_aspect) const;
        // Legacy single-consumer adapter. New callers should scope their request.
        void SetDebugView(CaptureView view);
        void SetGeometryDiagnosticView(GeometryDiagnosticView view);
        GeometryDiagnosticInfo GetGeometryDiagnosticInfo() const;
        void SetClusterReferenceSettings(ClusterReferenceSettings s) {cluster_settings_.store(std::make_shared<const ClusterReferenceSettings>(std::move(s)));}
        ClusterReferenceSettings GetClusterReferenceSettings() const {return *cluster_settings_.load();}
        ClusterReferenceStatus GetClusterReferenceStatus() const {return *cluster_status_.load();}
        ClusterGpuStatus GetClusterGpuStatus() const {return *cluster_gpu_status_.load();}
        bool RequestComputeIndirectFixture(std::string mode) { return compute_fixture_.Request(std::move(mode)); }
        ComputeIndirectFixtureStatus GetComputeIndirectFixtureStatus() const { return compute_fixture_.Status(); }
        std::string ExecuteShaderLab(std::string_view operation, std::string_view arguments);
        ShaderLabProgress GetShaderLabProgress() const { return shader_lab_.GetProgress(); }
        std::shared_ptr<const RenderGraphObservationFrame> GetPublishedGraph() const
        {
            const auto metrics = published_metrics_.load(std::memory_order_acquire);
            return metrics && HasSceneRenderer() ? metrics->profile.graph : nullptr;
        }
        void SetDebugViewDemand(DebugViewConsumer consumer,
                                std::optional<CaptureView> view);
        bool RequestPathTraceSettings(PathTraceSettings settings);
        bool RequestPathTraceSettings(
            PathTraceSettings settings,
            std::function<void(PathTraceSettingsApplyResult)> completion);
        PathTraceSettings GetRequestedPathTraceSettings() const;
        bool IsPathTracingAvailable() const noexcept
        {
            return path_tracing_available_.load(std::memory_order_acquire);
        }
        bool HasSceneRenderer() const noexcept
        {
            return scene_renderer_available_.load(std::memory_order_acquire);
        }
        bool RequestScreenSpaceAoSettings(ScreenSpaceAoSettings settings);
        bool RequestScreenSpaceAoSettings(
            ScreenSpaceAoSettings settings,
            std::function<void(ScreenSpaceAoSettingsApplyResult)> completion);
        ScreenSpaceAoSettings GetRequestedScreenSpaceAoSettings() const;
        bool RequestHeightFogSettings(HeightFogSettings settings);
        bool RequestHeightFogSettings(
            HeightFogSettings settings,
            std::function<void(HeightFogSettingsApplyResult)> completion);
        HeightFogSettings GetRequestedHeightFogSettings() const;
        bool RequestTemporalAaSettings(TemporalAaSettings settings);
        bool RequestTemporalAaSettings(
            TemporalAaSettings settings,
            std::function<void(TemporalAaSettingsApplyResult)> completion);
        TemporalAaSettings GetRequestedTemporalAaSettings() const;
        void RequestPathTraceProbeMode(PathTraceProbeMode mode);
        bool RequestPathTraceProbeMode(
            PathTraceProbeMode mode,
            std::function<void(PathTraceSettingsApplyResult)> completion);
        void RequestPathTraceDispatchFailureInjection() noexcept;
        CaptureView GetDebugView() const;
        graphics::RenderTargetView GetDebugRenderTargetView() const;
        // The editor provides its available viewport extent. Reallocation happens
        // at the next safe frame boundary, never while UI is reading the view.
        void RequestSceneRenderTargetExtent(uint32_t width, uint32_t height);
        struct RenderSystemMetrics
        {
            uint32_t prepared_shader_count = 0;
            uint64_t triangle_count = 0;
            std::optional<float> gpu_usage_percent;
            RenderProfileSnapshot profile;
            GpuStats gpu_stats;
        };
        RenderSystemMetrics GetMetrics() const;
        // Returns the last fully completed frame without racing the render thread.
        RenderSystemMetrics GetPublishedMetrics() const;
        IRenderableSourceSink *GetRenderableSourceSink()
        { return scene_coordinator_.GetRenderableSourceSink(); }
        ILightSourceSink *GetLightSourceSink()
        { return scene_coordinator_.GetLightSourceSink(); }
        ICameraSourceSink *GetCameraSourceSink()
        { return scene_coordinator_.GetCameraSourceSink(); }
        IParticleSourceSink *GetParticleSourceSink()
        { return scene_coordinator_.GetParticleSourceSink(); }
        IEnvironmentSourceSink *GetEnvironmentSourceSink()
        { return scene_coordinator_.GetEnvironmentSourceSink(); }
        graphics::IEditorPresentationBridge *GetEditorPresentationBridge();
        // Borrowed immutable CPU shader catalog, available once render assets
        // have been prepared. Editor presentation can initialize optional UI
        // pipelines without taking ownership of Asset or Graphics resources.
        std::shared_ptr<const PreparedRenderAssetCatalog>
        GetEditorPresentationAssets() const;
        // Borrowed Runtime/tooling boundary. RenderSystem owns the implementation
        // and cancels any pending request before this object is destroyed.
        IRenderCaptureService *GetRenderCaptureService();
    private:
        // RuntimeContext is the normal composition root. The public lifecycle
        // functions remain directly callable so orchestration can be tested with
        // an injected existing RenderBackend factory.
        friend class runtime::RuntimeContext;

        void CleanupOwnedState();
        void CleanupSceneState();
        bool IsState(RenderSystemLifecycleState expected) const;
        void ObserveProfileFrame();
        void PublishMetricsSnapshot();
        void PreparePipelineTransaction(const RenderSceneFrameInput &);
        const DeferredRenderer *GetPresentationRenderer() const;
        bool RecordRetainedPresentation(const std::function<void()> &);

        FrameContext *GetCurrentFrameContext();

    private:
        std::unique_ptr<graphics::RenderBackend> backend_;
        std::unique_ptr<MaterialSystem> material_system_;
        std::unique_ptr<RenderResourceResolver> resource_resolver_;
        std::unique_ptr<DeferredRenderer> deferred_renderer_;
        std::unique_ptr<PipelineActivation> pipeline_activation_;
        uint64_t pipeline_environment_epoch_ = 0;
        std::vector<FrameContext> frame_contexts_;
        RenderSceneCoordinator scene_coordinator_;
        std::shared_ptr<const PreparedRenderAssetCatalog> prepared_assets_;
        std::shared_ptr<const PreparedRenderAssetCatalog> editor_presentation_assets_;
        std::unique_ptr<RenderCaptureService> render_capture_service_;
        std::function<CaptureResult()> window_capture_;
        uint64_t frame_number_ = 0;
        float elapsed_seconds_ = 0.0f;
        FrameContext *active_frame_context_ = nullptr;
        uint64_t renderer_context_id_ = 0;
        RenderSystemLifecycleState lifecycle_state_ =
            RenderSystemLifecycleState::Uninitialized;
        std::string last_diagnostic_;
        bool backend_initialized_ = false;
        bool ray_tracing_enabled_ = true;
        bool path_tracing_enabled_ = true;
        std::atomic<bool> path_tracing_available_{false};
        std::atomic<bool> scene_renderer_available_{false};
        RenderSystemLifecycleState frame_return_state_ =
            RenderSystemLifecycleState::Uninitialized;
        RenderProfileSnapshot profile_;
        uint64_t legacy_catalog_generation_ = 0;
        std::array<size_t, static_cast<size_t>(RenderProfilePass::Count)> legacy_alias_counts_{};
        RenderGraphObservationCollector graph_observations_;
        std::vector<graphics::GpuProfileTiming> completed_graph_timings_;
        std::atomic<std::shared_ptr<const RenderSystemMetrics>> published_metrics_;
        RenderProfileWindow profile_window_{GetSponzaProfileScenario().warmup_frames,
                                            GetSponzaProfileScenario().sample_frames};
        std::chrono::steady_clock::time_point profile_frame_start_{};
        bool profile_scene_seen_ = false;
        CaptureView debug_view_ = CaptureView::SceneColor;
        mutable std::mutex request_mutex_;
        std::atomic<GeometryDiagnosticView> geometry_diagnostic_view_{GeometryDiagnosticView::Lit};
        ComputeIndirectFixture compute_fixture_;
        ShaderLab shader_lab_;
        bool shader_lab_frame_ = false;
        std::atomic<std::shared_ptr<const ClusterReferenceSettings>> cluster_settings_{std::make_shared<const ClusterReferenceSettings>()};
        std::atomic<std::shared_ptr<const ClusterReferenceStatus>> cluster_status_{std::make_shared<const ClusterReferenceStatus>()};
        std::atomic<std::shared_ptr<const ClusterGpuStatus>> cluster_gpu_status_{std::make_shared<const ClusterGpuStatus>()};
        std::atomic<bool> triangle_view_available_{false};
        std::atomic<bool> cluster_view_available_{false};
        std::shared_ptr<const PreparedRenderAssetCatalog>
            pending_editor_presentation_assets_;
        std::array<std::optional<CaptureView>,
                   static_cast<std::size_t>(DebugViewConsumer::Count)> debug_view_demands_{};
        PathTraceSettings requested_path_trace_settings_{};
        ScreenSpaceAoSettings requested_screen_space_ao_settings_{};
        HeightFogSettings requested_height_fog_settings_{};
        TemporalAaSettings requested_temporal_aa_settings_{};
        std::optional<PathTraceSettings> pending_path_trace_settings_;
        std::function<void(PathTraceSettingsApplyResult)>
            pending_path_trace_settings_completion_;
        std::optional<ScreenSpaceAoSettings> pending_screen_space_ao_settings_;
        std::function<void(ScreenSpaceAoSettingsApplyResult)>
            pending_screen_space_ao_completion_;
        std::optional<HeightFogSettings> pending_height_fog_settings_;
        std::function<void(HeightFogSettingsApplyResult)> pending_height_fog_completion_;
        std::optional<TemporalAaSettings> pending_temporal_aa_settings_;
        std::function<void(TemporalAaSettingsApplyResult)> pending_temporal_aa_completion_;
        std::optional<std::pair<uint64_t,
            std::shared_ptr<const PreparedRenderAssetCatalog>>> pending_catalog_update_;
        std::map<uint64_t, PreparedAssetsUpdateResult> catalog_update_results_;
        std::atomic<uint64_t> applied_catalog_update_{0};
        uint64_t next_catalog_update_ = 1;
        std::atomic<bool> requested_profile_window_reset_{false};
        std::atomic<bool> requested_path_trace_dispatch_failure_{false};
    };
}

#endif
