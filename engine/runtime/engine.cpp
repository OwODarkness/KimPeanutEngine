#include "engine.h"
#include <cassert>
#include <chrono>
#include <exception>
#include <stdexcept>
#include <utility>
#include <vector>
#include "runtime_global_context.h"
#include "window/window_system.h"
#include "log/log_system.h"
#include "log/logger.h"
#include "config/path.h"
#include "bootstrap/bootstrap.h"
#include "asset/asset_manager.h"
#include "asset/utility.h"
#include "render/render_system.h"
#include "gameplay/world/gameplay_world.h"
#include "module/engine_module.h"

namespace kpengine
{
    namespace runtime
    {

        RenderFrameBeginDisposition ClassifyRenderFrameBegin(
            bool began, render::RenderSystemLifecycleState state)
        {
            if (began && state == render::RenderSystemLifecycleState::FrameActive)
            {
                return RenderFrameBeginDisposition::Record;
            }
            if (!began && state == render::RenderSystemLifecycleState::Ready)
            {
                return RenderFrameBeginDisposition::SkipRecoverable;
            }
            return RenderFrameBeginDisposition::Fatal;
        }

        template <typename Callback>
        class ScopeGuard final
        {
        public:
            explicit ScopeGuard(Callback callback) : callback_(std::move(callback)) {}
            ~ScopeGuard() noexcept
            {
                if (active_)
                {
                    callback_();
                }
            }

            void Dismiss() noexcept { active_ = false; }

        private:
            Callback callback_;
            bool active_ = true;
        };

        const char *StartupPhaseName(const StartupPhase phase) noexcept
        {
            switch (phase)
            {
            case StartupPhase::Cold: return "cold";
            case StartupPhase::PresentationStarting: return "presentation_starting";
            case StartupPhase::PresentationReady: return "presentation_ready";
            case StartupPhase::LoadingAssets: return "loading_assets";
            case StartupPhase::PreparingCpuArtifacts: return "preparing_cpu_artifacts";
            case StartupPhase::PromotingSceneRenderer: return "promoting_scene_renderer";
            case StartupPhase::InstantiatingLevel: return "instantiating_level";
            case StartupPhase::ActivatingApplicationPresentation: return "activating_presentation";
            case StartupPhase::Ready: return "ready";
            case StartupPhase::Closing: return "closing";
            case StartupPhase::Failed: return "failed";
            case StartupPhase::Cancelled: return "cancelled";
            case StartupPhase::RolledBack: return "rolled_back";
            }
            return "unknown";
        }

        command::CommandAgentStartupStatus ToCommandAgentStartupStatus(
            const StartupSnapshot &snapshot)
        {
            command::CommandAgentStartupStatus result;
            result.phase = StartupPhaseName(snapshot.phase);
            result.display_label = snapshot.display_label;
            result.diagnostic = snapshot.diagnostic;
            result.completed_units = snapshot.progress.completed_units;
            result.total_units = snapshot.progress.total_units;
            result.total_known = snapshot.progress.total_known;
            result.fraction = snapshot.progress.fraction;
            if (snapshot.asset.has_value())
            {
                const asset::AssetLoadSummary &summary = snapshot.asset->summary;
                result.asset_operations_started = summary.operations_started;
                result.asset_operations_active = summary.operations_active;
                result.asset_operations_succeeded = summary.operations_succeeded;
                result.asset_operations_failed = summary.operations_failed;
            }
            return result;
        }

        constexpr float fps_alpha = 0.1f;

        Engine::Engine() = default;

        Engine::~Engine()
        {
            if (render_thread_.joinable())
            {
                AbortStartupTransaction();
            }
            if (command_transport_)
            {
                command_transport_->Stop();
                command_transport_.reset();
            }
            performance_stats_commands_ = {};
            graph_inspection_commands_ = {};
            ShutdownApplicationHost();
            ShutdownModules();
        }

        void Engine::RegisterModule(std::unique_ptr<module::EngineModule> module)
        {
            if (!module)
            {
                throw std::invalid_argument("Engine cannot register a null module");
            }
            if (initialization_started_ || render_thread_.joinable() || cleared_)
            {
                throw std::runtime_error(
                    "Engine modules must be registered before Engine::Initialize");
            }

            module->OnRegister(*this);
            modules_.push_back(std::move(module));
        }

        void Engine::SetCommandTransportConfig(command::LocalCommandTransportConfig config)
        {
            command_transport_config_ = std::move(config);
        }

        void Engine::SetApplicationMode(std::string application_id)
        {
            if (initialization_started_ || render_thread_.joinable() || cleared_)
            {
                throw std::runtime_error(
                    "application mode must be set before Engine::Initialize");
            }
            const std::optional<ApplicationHostDescriptor> descriptor =
                ApplicationHostRegistry::Global().Find(application_id);
            if (!descriptor.has_value())
            {
                throw std::invalid_argument("application id '" + application_id +
                                            "' is not registered");
            }
            application_mode_ = std::move(application_id);
            application_host_layout_ = descriptor->layout;
            ticks_gameplay_world_ = descriptor->ticks_gameplay_world;
        }

        void Engine::SetApplicationHost(std::unique_ptr<IApplicationHost> application_host)
        {
            if (initialization_started_ || render_thread_.joinable() || cleared_)
            {
                throw std::runtime_error(
                    "application host must be supplied before Engine::Initialize");
            }
            if (!application_host)
            {
                throw std::invalid_argument("application host cannot be null");
            }
            if (application_host_)
            {
                throw std::runtime_error("application host has already been supplied");
            }
            application_host_ = std::move(application_host);
        }

        void Engine::SetGraphicsAPI(GraphicsAPIType api_type)
        {
            if (api_type != GraphicsAPIType::GRAPHICS_API_UNKNOW)
            {
                graphics_api_type_ = api_type;
                global_runtime_context.graphics_api_type_ = api_type;
            }
        }

        void Engine::SetVSync(bool enabled)
        {
            if (initialization_started_ || cleared_)
            {
                return;
            }
            global_runtime_context.vsync_ = enabled;
        }

        void Engine::SetStartupLevelOverride(std::string authored_or_normalized_path)
        {
            if (initialization_started_ || startup_level_loaded_ || render_thread_.joinable() ||
                cleared_)
            {
                throw std::runtime_error(
                    "startup level override must be set before Engine::Initialize");
            }

            std::string normalized_path;
            if (!asset::NormalizeAssetRootRelativePath(
                    authored_or_normalized_path, asset::AssetType::KPAT_Level, normalized_path) ||
                normalized_path == "level" || normalized_path.rfind("level/", 0) != 0)
            {
                throw std::runtime_error(
                    "startup level override must be an Asset-root-relative level/*.level path");
            }
            startup_level_override_ = std::move(normalized_path);
        }

        StartupSnapshot Engine::GetStartupSnapshot() const
        {
            return startup_coordinator_.GetSnapshot();
        }

        void Engine::Initialize()
        {
            if (cleared_)
            {
                throw std::runtime_error(
                    "Engine cannot be initialized after Clear(); create a new Engine");
            }
            if (render_thread_.joinable())
            {
                throw std::runtime_error("Engine is already initialized");
            }
            KP_LOG("EngineLog", LOG_LEVEL_INFO, "Engine initializing...");
            KP_LOG("EngineLog", LOG_LEVEL_INFO, "Application mode: %s",
                   application_mode_.c_str());
            if (!application_host_)
            {
                throw std::runtime_error(
                    "application host must be composed before Engine::Initialize");
            }
            std::string host_diagnostic;
            // Installed before command services exist so the registration already
            // has it: a standalone host owns its window, and that window is
            // created on the render thread, so this must stay a per-call lookup.
            global_runtime_context.SetHostWindowResolver(
                [this]() -> WindowSystem *
                {
                    return application_host_ != nullptr ? application_host_->GetHostWindow()
                                                        : nullptr;
                });
            // Same reason: the host owns state Runtime cannot name, so it
            // contributes its own command providers when the registry appears.
            global_runtime_context.SetHostCommandRegistrar(
                [this](command::CommandRegistry &registry, std::string &diagnostic)
                {
                    return application_host_ != nullptr
                               ? application_host_->RegisterHostCommands(registry, diagnostic)
                               : true;
                });
            global_runtime_context.SetRenderPipelineSelection("pipeline/scene3d.renderpipeline",
                "application composition default: " + application_mode_);
            global_runtime_context.InitializeSettings();
            if (!IsStandaloneViewerMode() &&
                !application_host_->Initialize(*this, host_diagnostic))
            {
                application_host_->Shutdown();
                application_host_.reset();
                throw std::runtime_error("Application host initialization failed: " +
                                         host_diagnostic);
            }
            initialization_started_ = true;
            shutdown_requested_.store(false);
            startup_coordinator_.Begin();
            startup_coordinator_.SetPhase(StartupPhase::PresentationStarting,
                                          "Starting presentation");
            auto startup_guard = ScopeGuard{[this]() noexcept { AbortStartupTransaction(); }};

            InitializeModules();

            // Open a bootstrap-safe registry before render and asset startup.
            global_runtime_context.game_thread_id_ = std::this_thread::get_id();
            global_runtime_context.InitializeCommandServices();
            StartCommandTransport();

            if (IsStandaloneViewerMode())
            {
                // The viewer serves Runtime commands without scene services: it
                // owns its own window and backend, so only the registry is
                // created here and AreSceneServicesInitialized stays false.
                // Started before the render thread so the port is already
                // listening by the time the first frame is produced.
                {
                    std::lock_guard<std::mutex> lock(render_start_mutex_);
                    is_render_thread_loaded_ = false;
                    render_start_succeeded_ = false;
                    render_start_diagnostic_.clear();
                }
                startup_access_barrier_.Begin();
                render_thread_ = std::thread(&Engine::RenderThreadFunc, this);
                std::unique_lock<std::mutex> lock(render_start_mutex_);
                render_start_cv_.wait(lock, [this] { return is_render_thread_loaded_; });
                if (!render_start_succeeded_)
                {
                    const std::string diagnostic = render_start_diagnostic_;
                    lock.unlock();
                    if (render_thread_.joinable())
                    {
                        render_thread_.join();
                    }
                    throw std::runtime_error(application_mode_ + " startup failed: " + diagnostic);
                }
                startup_coordinator_.SetPhase(StartupPhase::ActivatingApplicationPresentation,
                                              "Activating " + application_mode_);
                startup_coordinator_.SetReady();
                EndStartupAccess();
                KP_LOG("EngineLog", LOG_LEVEL_INFO,
                       "%s initialized", application_mode_.c_str());
                startup_guard.Dismiss();
                return;
            }

            try
            {
                if (!UsesHostPresentation() && application_host_ != nullptr)
                {
                    std::string diagnostic;
                    if (!application_host_->InitializePresentationServices(*this, diagnostic))
                        throw std::runtime_error(
                            "Application presentation service initialization failed: " +
                            diagnostic);
                }
                startup_asset_session_ = asset::AssetManager::GetInstance().BeginLoadObservation();
            }
            catch (const std::exception &error)
            {
                startup_coordinator_.Fail(error.what());
                throw;
            }
            catch (...)
            {
                startup_coordinator_.Fail("Unknown exception attaching startup services");
                throw;
            }
            if (startup_asset_session_)
            {
                startup_coordinator_.SetAssetSession(*startup_asset_session_);
            }

            // [thread model] Main OS thread = game thread. The render thread is spawned
            // below; it creates the window/context itself (RenderThreadFunc) so the GPU
            // context lives on the render thread.
            {
                std::lock_guard<std::mutex> lock(render_start_mutex_);
                is_render_thread_loaded_ = false;
                render_start_succeeded_ = false;
                render_start_diagnostic_.clear();
            }
            {
                std::lock_guard<std::mutex> lock(startup_decision_mutex_);
                startup_decision_ = StartupDecision::Pending;
            }
            {
                std::lock_guard<std::mutex> lock(render_promotion_mutex_);
                render_promotion_finished_ = false;
                render_promotion_succeeded_ = false;
                render_promotion_diagnostic_.clear();
            }
            {
                std::lock_guard<std::mutex> lock(presentation_promotion_mutex_);
                presentation_promotion_finished_ = false;
                presentation_promotion_succeeded_ = false;
                presentation_promotion_diagnostic_.clear();
            }
            {
                std::lock_guard<std::mutex> lock(startup_ready_mutex_);
                startup_ready_for_render_ = false;
            }
            {
                startup_access_barrier_.Begin();
            }
            render_thread_ = std::thread(&Engine::RenderThreadFunc, this);

            // Wait for the render thread to finish window/context setup before
            // returning, so the game thread can start producing frames safely.
            {
                std::unique_lock<std::mutex> lock(render_start_mutex_);
                render_start_cv_.wait(lock, [this]
                                      { return is_render_thread_loaded_; });
            }

            bool render_start_succeeded = false;
            std::string render_start_diagnostic;
            {
                std::lock_guard<std::mutex> lock(render_start_mutex_);
                render_start_succeeded = render_start_succeeded_;
                render_start_diagnostic = render_start_diagnostic_;
            }
            if (!render_start_succeeded)
            {
                if (render_thread_.joinable())
                {
                    render_thread_.join();
                }
                throw std::runtime_error(
                    "RenderSystem startup failed: " + render_start_diagnostic);
            }

            const RuntimeContext::StartupResult reflection_result =
                global_runtime_context.InitializeReflection();
            if (!reflection_result)
            {
                startup_coordinator_.Fail(reflection_result.diagnostic);
                throw std::runtime_error("Runtime reflection startup failed: " +
                                         reflection_result.diagnostic);
            }

            command::CommandRegistry *const registry =
                global_runtime_context.GetCommandRegistry();
            if (registry != nullptr && global_runtime_context.render_system_ != nullptr)
            {
                auto graph_commands = render::RegisterRenderGraphCommands(*registry, [this] {
                    return global_runtime_context.render_system_->GetPublishedMetrics().profile.graph;
                }, [this] { return global_runtime_context.render_system_->GetPublishedMetrics().profile.graph_last_failure; });
                if (graph_commands.succeeded) graph_inspection_commands_ = std::move(graph_commands);
                else KP_LOG("EngineLog", LOG_LEVEL_ERROR, "Could not register graph inspection: %s", graph_commands.diagnostic.c_str());
                auto registration = RegisterPerformanceStatsCommands(
                    *registry,
                    [this]
                    {
                        const render::RenderSystem::RenderSystemMetrics metrics =
                            global_runtime_context.render_system_->GetPublishedMetrics();
                        const FrameLoopMetrics frame = GetFrameLoopMetrics();
                        return PerformanceStatsSnapshot{
                            metrics.profile,
                            {frame.frame_total_ms, frame.game_wait_ms, frame.render_work_ms,
                             frame.frame_pacing_ms, frame.game_tick_work_ms,
                             frame.game_tick_pacing_ms},
                            metrics.triangle_count,
                            metrics.gpu_usage_percent,
                            metrics.gpu_stats};
                    });
                if (!registration.IsSuccess())
                {
                    KP_LOG("EngineLog", LOG_LEVEL_ERROR,
                           "Could not register performance stats commands: %s",
                           registration.diagnostic.c_str());
                }
                else
                {
                    performance_stats_commands_ = std::move(registration);
                }
            }

            startup_coordinator_.SetPhase(StartupPhase::LoadingAssets,
                                          "Loading startup assets");
            asset::AssetManager &asset_manager = asset::AssetManager::GetInstance();
            const std::size_t live_asset_count_before =
                asset_manager.GetTotalLiveAssetCount();
            const asset::TextureVariantProfile texture_profile =
                global_runtime_context.render_system_ != nullptr &&
                        global_runtime_context.render_system_->
                            SupportsCompleteBlockCompressedTextureProfile()
                    ? asset::TextureVariantProfile::BlockCompressed
                    : asset::TextureVariantProfile::Portable;
            asset_manager.SetTextureVariantProfile(texture_profile);
            // Complete scene textures before presentation so mip promotion
            // cannot repeatedly invalidate the initial path-tracing history.
            constexpr std::uint32_t kStreamingTextureMipLevels = 6;
            asset_manager.SetInitialTextureMipLevelCount(
                UsesHostPresentation() ? kStreamingTextureMipLevels : 0U);
            const auto asset_loading_started = std::chrono::steady_clock::now();
            try
            {
                if (!UsesHostPresentation())
                {
                    LoadStartupLevel(*startup_asset_session_);
                }
            }
            catch (const std::exception &error)
            {
                startup_coordinator_.Fail(error.what());
                throw;
            }
            catch (...)
            {
                startup_coordinator_.Fail("Unknown exception loading startup assets");
                throw;
            }
            asset_manager.SetInitialTextureMipLevelCount(kStreamingTextureMipLevels);
            startup_asset_session_->Seal();
            const auto asset_loading_elapsed = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - asset_loading_started).count();
            const std::size_t live_asset_count_after = asset_manager.GetTotalLiveAssetCount();
            const std::size_t registered_asset_count =
                live_asset_count_after >= live_asset_count_before
                    ? live_asset_count_after - live_asset_count_before
                    : 0;
            const asset::AssetLoadSnapshot asset_snapshot =
                startup_asset_session_->GetSnapshot();
            KP_LOG("EngineLog", LOG_LEVEL_INFO,
                   "Startup asset loading complete: %zu assets registered in %.3f ms "
                   "(%u load operations, %u cache hits)",
                   registered_asset_count, asset_loading_elapsed,
                   asset_snapshot.summary.operations_started,
                   asset_snapshot.summary.cache_hits);
            if (shutdown_requested_.load(std::memory_order_acquire))
            {
                throw std::runtime_error("Startup cancelled while loading assets");
            }
            startup_coordinator_.SetPhase(StartupPhase::PreparingCpuArtifacts,
                                          "Preparing CPU render artifacts");
            RuntimeContext::StartupResult render_asset_result;
            try
            {
                render_asset_result = UsesHostPresentation()
                                          ? global_runtime_context.PrepareRenderAssets(
                                                application_host_->GetRenderAssetRoots(),
                                                application_host_->GetRenderEnvironmentSource())
                                          : global_runtime_context.PrepareRenderAssets();
            }
            catch (const std::exception &error)
            {
                startup_coordinator_.Fail(error.what());
                throw;
            }
            catch (...)
            {
                startup_coordinator_.Fail("Unknown exception preparing CPU render artifacts");
                throw;
            }
            if (!render_asset_result)
            {
                startup_coordinator_.Fail(render_asset_result.diagnostic);
                throw std::runtime_error("Render asset preparation failed: " +
                                         render_asset_result.diagnostic);
            }
            if (shutdown_requested_.load(std::memory_order_acquire))
            {
                throw std::runtime_error("Startup cancelled while preparing CPU artifacts");
            }

            startup_coordinator_.SetPhase(StartupPhase::PromotingSceneRenderer,
                                          "Promoting scene renderer");
            PublishStartupDecision(StartupDecision::Promote);
            {
                std::unique_lock<std::mutex> lock(render_promotion_mutex_);
                render_promotion_cv_.wait(lock,
                                          [this]
                                          {
                                              return render_promotion_finished_ ||
                                                     shutdown_requested_.load(std::memory_order_acquire);
                                          });
                if (!render_promotion_succeeded_)
                {
                    startup_coordinator_.Fail(render_promotion_diagnostic_);
                    throw std::runtime_error("Render scene promotion failed: " +
                                             render_promotion_diagnostic_);
                }
                if (shutdown_requested_.load(std::memory_order_acquire))
                {
                    throw std::runtime_error("Startup cancelled during scene promotion");
                }
            }

            startup_coordinator_.SetPhase(StartupPhase::InstantiatingLevel,
                                          "Instantiating startup level");
            const RuntimeContext::StartupResult startup_result =
                UsesHostPresentation()
                    ? RuntimeContext::StartupResult{true, {}}
                    : global_runtime_context.FinalizeGameStartup();
            if (!startup_result)
            {
                startup_coordinator_.Fail(startup_result.diagnostic);
                PublishStartupDecision(StartupDecision::Abort);
                throw std::runtime_error("Runtime startup failed: " + startup_result.diagnostic);
            }

            if (!UsesHostPresentation() && application_host_ != nullptr)
            {
                startup_coordinator_.SetPhase(
                    StartupPhase::ActivatingApplicationPresentation,
                    "Activating application presentation");
                std::string diagnostic;
                if (!application_host_->ActivatePresentation(diagnostic))
                    throw std::runtime_error(
                        "Application presentation activation failed: " + diagnostic);
            }

            PublishStartupDecision(StartupDecision::Commit);
            {
                if (UsesHostPresentation())
                {
                    std::lock_guard<std::mutex> lock(presentation_promotion_mutex_);
                    presentation_promotion_succeeded_ = true;
                    presentation_promotion_finished_ = true;
                }
                std::unique_lock<std::mutex> lock(presentation_promotion_mutex_);
                presentation_promotion_cv_.wait(lock,
                                          [this]
                                          {
                                              return presentation_promotion_finished_ ||
                                                     shutdown_requested_.load(std::memory_order_acquire);
                                          });
                if (!presentation_promotion_succeeded_)
                {
                    startup_coordinator_.Fail(presentation_promotion_diagnostic_);
                    throw std::runtime_error("Application presentation promotion failed: " +
                                             presentation_promotion_diagnostic_);
                }
            }
            if (shutdown_requested_.load(std::memory_order_acquire))
            {
                startup_coordinator_.Cancel("Startup cancelled during application presentation promotion");
                throw std::runtime_error("Startup cancelled during application presentation promotion");
            }
            startup_coordinator_.SetReady();
            EndStartupAccess();
            {
                std::lock_guard<std::mutex> lock(startup_ready_mutex_);
                startup_ready_for_render_ = true;
            }
            startup_ready_cv_.notify_all();
            KP_LOG("EngineLog", LOG_LEVEL_INFO, "Engine initialize successfully");
            startup_guard.Dismiss();
        }

        void Engine::PublishStartupDecision(const StartupDecision decision) noexcept
        {
            {
                std::lock_guard<std::mutex> lock(startup_decision_mutex_);
                if (decision == StartupDecision::Abort ||
                    startup_decision_ == StartupDecision::Pending ||
                    (startup_decision_ == StartupDecision::Promote &&
                     decision == StartupDecision::Commit))
                {
                    startup_decision_ = decision;
                }
            }
            startup_decision_cv_.notify_all();
        }

        void Engine::AbortStartupTransaction() noexcept
        {
            if (command_transport_)
            {
                command_transport_->Stop();
                command_transport_.reset();
            }
            SealStartupObservation();
            EndStartupAccess();
            shutdown_requested_.store(true, std::memory_order_release);
            {
                std::lock_guard<std::mutex> lock(game_ready_mutex_);
                is_game_thread_loaded_ = true;
            }
            game_ready_cv_.notify_all();
            PublishStartupDecision(StartupDecision::Abort);
            try
            {
                startup_coordinator_.Cancel("Startup aborted");
            }
            catch (...)
            {
            }
            startup_coordinator_.Rollback();
            {
                std::lock_guard<std::mutex> lock(startup_ready_mutex_);
                startup_ready_for_render_ = false;
            }
            startup_ready_cv_.notify_all();
            if (render_thread_.joinable())
            {
                render_thread_.join();
            }
            ShutdownApplicationHost();
            ShutdownModules();
        }

        void Engine::EndStartupAccess() noexcept
        {
            startup_access_barrier_.End();
        }

        void Engine::WaitForStartupAccessToEnd() noexcept
        {
            startup_access_barrier_.WaitForEnd();
        }

        void Engine::SealStartupObservation() noexcept
        {
            if (startup_asset_session_)
            {
                startup_asset_session_->Seal();
            }
        }

        void Engine::LoadStartupLevel(const asset::AssetLoadSession &session)
        {
            if (startup_level_loaded_)
            {
                return;
            }

            const bootstrap::BootstrapConfig config = bootstrap::ReadBootstrap(GetBootstrapPath());
            const bool has_override = startup_level_override_.has_value();
            const std::string &selected_level =
                has_override ? *startup_level_override_ : config.startup_level;
            const char *selection_source = has_override ? "CLI --startup-level" : "Bootstrap";
            asset::AssetID level_asset{};
            try
            {
                level_asset = asset::AssetManager::GetInstance().LoadSync(
                    GetAssetDirectory() + selected_level, session);
            }
            catch (const std::exception &error)
            {
                throw std::runtime_error(std::string{selection_source} +
                                         " startup level failed to load '" + selected_level +
                                         "': " + error.what());
            }
            if (!level_asset.IsValid() || level_asset.type != asset::AssetType::KPAT_Level)
            {
                throw std::runtime_error(std::string{selection_source} +
                                         " startup level could not be loaded: " + selected_level);
            }
            global_runtime_context.SetStartupLevel(level_asset);
            KP_LOG("EngineLog", LOG_LEVEL_INFO,
                   "Startup level loaded from %s: %s", selection_source, selected_level.c_str());
            startup_level_loaded_ = true;
        }

        void Engine::Clear()
        {
            if (render_thread_.joinable())
            {
                AbortStartupTransaction();
            }
            if (command_transport_)
            {
                command_transport_->Stop();
                command_transport_.reset();
            }
            performance_stats_commands_ = {};
            graph_inspection_commands_ = {};
            // The application host owns optional presentation state. Its final
            // shutdown runs after the render thread joined.
            ShutdownApplicationHost();
            ShutdownModules();

            // RuntimeContext::Clear() is terminal: it releases the global
            // composition root rather than leaving a reconstructible shell.
            startup_level_loaded_ = false;
            cleared_ = true;
        }

#ifdef _WIN32
        // Windows rounds Sleep() up to the scheduler's timer granularity, which
        // defaults to about 15.6 ms. The game lane paces itself with a sub-frame
        // sleep, so that rounding made its tick period land near 15 ms instead of
        // the requested ~8 ms. The render lane is lock-stepped to that tick, so
        // the whole frame rate followed the game lane and the render lane spent a
        // third of every frame waiting. Raising the resolution for the duration of
        // the run lets the pacing sleep do what it asks. The trade-off is that a
        // finer timer can keep the CPU out of deeper idle states.
        extern "C" __declspec(dllimport) unsigned int __stdcall timeBeginPeriod(unsigned int);
        extern "C" __declspec(dllimport) unsigned int __stdcall timeEndPeriod(unsigned int);
#pragma comment(lib, "winmm.lib")

        class ScopedTimerResolution final
        {
        public:
            explicit ScopedTimerResolution(unsigned int milliseconds)
                : milliseconds_(milliseconds), raised_(timeBeginPeriod(milliseconds) == 0)
            {
            }

            ~ScopedTimerResolution()
            {
                if (raised_)
                {
                    timeEndPeriod(milliseconds_);
                }
            }

            ScopedTimerResolution(const ScopedTimerResolution &) = delete;
            ScopedTimerResolution &operator=(const ScopedTimerResolution &) = delete;

        private:
            unsigned int milliseconds_ = 0;
            bool raised_ = false;
        };
#endif

        void Engine::Run()
        {
#ifdef _WIN32
            const ScopedTimerResolution timer_resolution(1);
#endif
            // [thread model] This runs on the main OS thread — the game thread.
            while (!shutdown_requested_.load())
            {
                GameTick();
            }

            if (command_transport_)
            {
                command_transport_->Stop();
                command_transport_.reset();
            }

            // Wake the render thread out of its frame wait so it can observe
            // ShouldClose() and exit; otherwise join() below would hang on the CV wait.
            {
                std::lock_guard<std::mutex> lock(game_ready_mutex_);
                is_game_thread_loaded_ = true;
            }
            game_ready_cv_.notify_all();

            if (render_thread_.joinable())
            {
                render_thread_.join();
            }
            performance_stats_commands_ = {};
            graph_inspection_commands_ = {};
        }

        void Engine::StartCommandTransport()
        {
            if (!command_transport_config_.enabled)
            {
                return;
            }
            command::CommandRegistry *registry = global_runtime_context.GetCommandRegistry();
            if (registry == nullptr)
            {
                KP_LOG("EngineLog", LOG_LEVEL_ERROR,
                       "Local command transport was requested, but Runtime has no command registry");
                return;
            }
            command_transport_config_.startup_status_provider = [this]
            {
                return ToCommandAgentStartupStatus(GetStartupSnapshot());
            };
            command_transport_ = std::make_unique<command::CommandLocalTransport>(
                *registry, command_transport_config_);
            std::string diagnostic;
            if (!command_transport_->Start(diagnostic))
            {
                KP_LOG("EngineLog", LOG_LEVEL_ERROR,
                       "Local command transport did not start: %s", diagnostic.c_str());
                command_transport_.reset();
                throw std::runtime_error("Local command transport startup failed: " + diagnostic);
            }
            KP_LOG("EngineLog", LOG_LEVEL_INFO,
                   "Local command transport listening on 127.0.0.1:%u",
                   command_transport_->BoundPort());
        }

        void Engine::ApplyQueuedWindowResize() noexcept
        {
            // Same resolution order the window command uses, so a resize queued
            // by the command lands on the window that is actually presenting.
            WindowSystem *window = application_host_ != nullptr
                                       ? application_host_->GetHostWindow()
                                       : nullptr;
            if (window == nullptr)
            {
                window = global_runtime_context.window_system_.get();
            }
            if (window != nullptr)
            {
                window->ApplyQueuedWindowSizeRequest();
            }
        }

        void Engine::GameTick()
        {
            using clock = std::chrono::steady_clock;
            const double target_frame_time = 1.0 / target_fps;
            auto frame_start = clock::now();

            // Pumped in every mode: a standalone host has its own registry and
            // transport so it can serve Runtime commands without scene services.
            // Both are only non-null when --agent-port asked for the transport.
            if (command_transport_)
            {
                command_transport_->PumpGameThread();
            }

            if (global_runtime_context.command_registry_)
            {
                global_runtime_context.command_registry_->PumpGameThread();
            }
            global_runtime_context.PumpSettingsProviders();

            if (TicksGameplayWorld() &&
                global_runtime_context.gameplay_world_)
            {
                global_runtime_context.TickGameplay(1.0f / target_fps);
            }

            if (application_host_ != nullptr)
            {
                std::string diagnostic;
                if (!application_host_->Tick(1.0f / target_fps, diagnostic))
                {
                    KP_LOG("EngineLog", LOG_LEVEL_ERROR,
                           "Application host '%s' tick failed: %s",
                           application_host_->Name(), diagnostic.c_str());
                    shutdown_requested_.store(true, std::memory_order_release);
                }
            }

            TickModules(1.0f / static_cast<float>(target_fps));

            {
                std::lock_guard<std::mutex> lock(game_ready_mutex_);
                is_game_thread_loaded_ = true;
            }
            game_ready_cv_.notify_one();

            auto frame_end = clock::now();
            game_tick_work_ms_.store(
                std::chrono::duration<double, std::milli>(frame_end - frame_start).count(),
                std::memory_order_relaxed);
            std::chrono::duration<double> elapsed = frame_end - frame_start;
            double sleep_seconds = target_frame_time - elapsed.count();

            double pacing_ms = 0.0;
            if (sleep_seconds > 0.0)
            {
                const auto pacing_started = clock::now();
                std::this_thread::sleep_for(std::chrono::duration<double>(sleep_seconds));
                pacing_ms =
                    std::chrono::duration<double, std::milli>(clock::now() - pacing_started)
                        .count();
            }
            game_tick_pacing_ms_.store(pacing_ms, std::memory_order_relaxed);
        }

        void Engine::InitializeModules()
        {
            initialized_module_count_ = 0;
            for (const std::unique_ptr<module::EngineModule> &module : modules_)
            {
                if (!module->Initialize(*this))
                {
                    throw std::runtime_error(
                        std::string("Module initialization failed: ") + module->Name());
                }
                ++initialized_module_count_;
            }
        }

        void Engine::TickModules(float delta_time) noexcept
        {
            for (std::size_t index = 0; index < initialized_module_count_; ++index)
            {
                module::EngineModule &module = *modules_[index];
                try
                {
                    module.Tick(delta_time);
                }
                catch (const std::exception &error)
                {
                    KP_LOG("EngineLog", LOG_LEVEL_ERROR,
                           "Module '%s' tick failed: %s", module.Name(), error.what());
                }
                catch (...)
                {
                    KP_LOG("EngineLog", LOG_LEVEL_ERROR,
                           "Module '%s' tick failed with an unknown exception",
                           module.Name());
                }
            }
        }

        void Engine::ShutdownModules() noexcept
        {
            while (initialized_module_count_ > 0)
            {
                --initialized_module_count_;
                try
                {
                    modules_[initialized_module_count_]->Shutdown();
                }
                catch (...)
                {
                    KP_LOG("EngineLog", LOG_LEVEL_ERROR,
                           "Module shutdown raised an exception");
                }
            }
        }

        void Engine::ShutdownApplicationHost() noexcept
        {
            if (application_host_ == nullptr)
            {
                return;
            }
            try
            {
                application_host_->Shutdown();
            }
            catch (...)
            {
                KP_LOG("EngineLog", LOG_LEVEL_ERROR,
                       "Application host shutdown raised an exception");
            }
            application_host_.reset();
        }

        void Engine::RenderThreadFunc()
        {
            if (IsStandaloneViewerMode())
            {
                RenderViewerThreadFunc();
                return;
            }
            // [thread model] The render thread owns the window + GPU context: it creates
            // them here (context.Initialize builds the window on this thread), then
            // presents every frame.
            bool render_start_signaled = false;
            bool presentation_ready_signaled = false;
            bool startup_committed = false;
            bool loading_frame_presented = false;
            bool context_cleared = false;
            bool render_host_shutdown = false;
            const auto shutdown_render_host = [this, &render_host_shutdown]() noexcept
            {
                if (render_host_shutdown)
                    return;
                render_host_shutdown = true;
                if (application_host_ != nullptr)
                    application_host_->ShutdownRenderThread();
            };
            const auto clear_context = [this, &context_cleared,
                                        &shutdown_render_host]() noexcept
            {
                if (context_cleared)
                {
                    return;
                }
                context_cleared = true;
                try
                {
                    startup_coordinator_.BeginClosing();
                    if (application_host_ != nullptr)
                    {
                        application_host_->BeginPresentationClosing();
                    }
                    global_runtime_context.Clear(
                        [this, &shutdown_render_host](
                            const RuntimeContext::ShutdownProgress &progress) noexcept
                        {
                            StartupProgress startup_progress{};
                            startup_progress.completed_units = progress.completed_units;
                            startup_progress.total_units = progress.total_units;
                            startup_progress.total_known = progress.total_units > 0U;
                            startup_progress.fraction = startup_progress.total_known
                                                            ? static_cast<float>(
                                                                  progress.completed_units) /
                                                                  static_cast<float>(
                                                                      progress.total_units)
                                                            : 0.0f;
                            startup_coordinator_.SetPhase(StartupPhase::Closing,
                                                          progress.label);
                            startup_coordinator_.SetProgress(startup_progress);
                            if (global_runtime_context.render_system_ != nullptr &&
                                global_runtime_context.window_system_ != nullptr)
                            {
                                try
                                {
                                    RenderLoadingTick();
                                }
                                catch (...)
                                {
                                    // Teardown must continue even if a final UI frame cannot
                                    // be presented after the backend starts shutting down.
                                }
                            }
                            if (progress.label == "Releasing renderer")
                                shutdown_render_host();
                        });
                }
                catch (...)
                {
                    // A thread entry point must never let cleanup escape into
                    // std::thread; the owning Engine still joins this thread.
                }
            };
            const auto signal_render_start =
                [this, &render_start_signaled](bool succeeded, const char *diagnostic) noexcept
            {
                if (render_start_signaled)
                {
                    return;
                }
                {
                    std::lock_guard<std::mutex> lock(render_start_mutex_);
                    if (is_render_thread_loaded_)
                    {
                        render_start_signaled = true;
                        return;
                    }
                    render_start_diagnostic_ = diagnostic != nullptr ? diagnostic : "";
                    render_start_succeeded_ = succeeded;
                    is_render_thread_loaded_ = true;
                    render_start_signaled = true;
                }
                render_start_cv_.notify_all();
            };

            std::string presentation_diagnostic;
            try
            {
                global_runtime_context.InitializePresentation();
                global_runtime_context.render_thread_id_ = std::this_thread::get_id();
                if (application_host_ &&
                    !application_host_->InitializePresentation(
                        *this, presentation_diagnostic))
                {
                    throw std::runtime_error(
                        "Application host presentation initialization failed: " +
                        presentation_diagnostic);
                }
            }
            catch (const std::exception &error)
            {
                signal_render_start(false, error.what());
                startup_coordinator_.Fail(error.what());
                PublishStartupDecision(StartupDecision::Abort);
                // Main is only waiting for the presentation result here; it
                // has not entered a RuntimeContext startup stage yet.
                EndStartupAccess();
                shutdown_requested_.store(true, std::memory_order_release);
                clear_context();
                shutdown_render_host();
                return;
            }
            catch (...)
            {
                signal_render_start(false, "unknown RenderSystem startup exception");
                startup_coordinator_.Fail("unknown RenderSystem startup exception");
                PublishStartupDecision(StartupDecision::Abort);
                EndStartupAccess();
                shutdown_requested_.store(true, std::memory_order_release);
                clear_context();
                shutdown_render_host();
                return;
            }

            try
            {
                startup_coordinator_.SetPhase(StartupPhase::PresentationReady,
                                              "Presentation ready");
                signal_render_start(true, "");
                presentation_ready_signaled = true;

                while (!shutdown_requested_.load(std::memory_order_acquire))
                {
                    StartupDecision decision = StartupDecision::Pending;
                    {
                        std::lock_guard<std::mutex> lock(startup_decision_mutex_);
                        decision = startup_decision_;
                    }
                    if (decision == StartupDecision::Abort)
                    {
                        break;
                    }

                    // Even a cache-hit startup must show the loading contract at
                    // least once. This prevents a fast transaction from jumping
                    // directly from presentation setup to the workspace tree.
                    if (!loading_frame_presented)
                    {
                        loading_frame_presented = RenderLoadingTick();
                        if (!loading_frame_presented)
                        {
                            continue;
                        }
                    }

                    if (decision == StartupDecision::Promote)
                    {
                        bool already_finished = false;
                        {
                            std::lock_guard<std::mutex> lock(render_promotion_mutex_);
                            already_finished = render_promotion_finished_;
                        }
                        if (!already_finished)
                        {
                            const RuntimeContext::StartupResult promotion =
                                global_runtime_context.PromoteRenderAssets();
                            {
                                std::lock_guard<std::mutex> lock(render_promotion_mutex_);
                                render_promotion_succeeded_ = promotion.success;
                                render_promotion_diagnostic_ = promotion.diagnostic;
                                render_promotion_finished_ = true;
                            }
                            render_promotion_cv_.notify_all();
                            if (!promotion)
                            {
                                startup_coordinator_.Fail(promotion.diagnostic);
                                PublishStartupDecision(StartupDecision::Abort);
                                shutdown_requested_.store(true, std::memory_order_release);
                                break;
                            }
                        }
                    }

                    if (decision == StartupDecision::Commit)
                    {
                        bool already_finished = false;
                        {
                            std::lock_guard<std::mutex> lock(presentation_promotion_mutex_);
                            already_finished = presentation_promotion_finished_;
                        }
                        if (!already_finished)
                        {
                            if (!UsesHostPresentation() && application_host_ != nullptr)
                            {
                                std::string diagnostic;
                                if (!application_host_->PromotePresentation(diagnostic))
                                    throw std::runtime_error(
                                        "Application presentation promotion failed: " +
                                        diagnostic);
                            }
                            {
                                std::lock_guard<std::mutex> lock(presentation_promotion_mutex_);
                                presentation_promotion_succeeded_ = true;
                                presentation_promotion_finished_ = true;
                            }
                            presentation_promotion_cv_.notify_all();
                            startup_committed = true;

                            // Do not draw a workspace frame until the game thread
                            // publishes Ready. This keeps the transition free of a
                            // premature or mixed frame.
                            std::unique_lock<std::mutex> lock(startup_ready_mutex_);
                            startup_ready_cv_.wait(lock,
                                                   [this]
                                                   {
                                                       return startup_ready_for_render_ ||
                                                              shutdown_requested_.load(std::memory_order_acquire);
                                                   });
                            if (!startup_ready_for_render_)
                            {
                                break;
                            }
                        }
                        RenderTick();
                    }
                    else
                    {
                        RenderLoadingTick();
                    }
                    // GLFW event handling and its close flag are render-thread-owned.
                    // Publish close to the game thread instead of reading GLFW there.
                    if (global_runtime_context.window_system_->ShouldClose())
                    {
                        if (!startup_committed)
                        {
                            startup_coordinator_.Cancel("Window closed during startup");
                        }
                        {
                            std::lock_guard<std::mutex> lock(render_promotion_mutex_);
                            if (!render_promotion_finished_)
                            {
                                render_promotion_succeeded_ = false;
                                render_promotion_diagnostic_ = "Window closed during startup";
                                render_promotion_finished_ = true;
                            }
                        }
                        render_promotion_cv_.notify_all();
                        {
                            std::lock_guard<std::mutex> lock(presentation_promotion_mutex_);
                            if (!presentation_promotion_finished_)
                            {
                                presentation_promotion_succeeded_ = false;
                                presentation_promotion_diagnostic_ =
                                    "Window closed during startup";
                                presentation_promotion_finished_ = true;
                            }
                        }
                        presentation_promotion_cv_.notify_all();
                        shutdown_requested_.store(true, std::memory_order_release);
                        PublishStartupDecision(StartupDecision::Abort);
                    }
                }

                // Keep application presentation alive for the early shutdown stages.
                // The progress callback releases render-thread resources before the
                // RenderSystem tears down its presentation bridge.
                WaitForStartupAccessToEnd();
                clear_context();
                shutdown_render_host();
            }
            catch (const std::exception &error)
            {
                signal_render_start(false, error.what());
                {
                    std::lock_guard<std::mutex> lock(render_promotion_mutex_);
                    render_promotion_diagnostic_ = error.what();
                    render_promotion_finished_ = true;
                }
                render_promotion_cv_.notify_all();
                {
                    std::lock_guard<std::mutex> lock(presentation_promotion_mutex_);
                    presentation_promotion_succeeded_ = false;
                    presentation_promotion_diagnostic_ = error.what();
                    presentation_promotion_finished_ = true;
                }
                presentation_promotion_cv_.notify_all();
                shutdown_requested_.store(true, std::memory_order_release);
                PublishStartupDecision(StartupDecision::Abort);
                if (presentation_ready_signaled)
                {
                    WaitForStartupAccessToEnd();
                }
                else
                {
                    EndStartupAccess();
                }
                clear_context();
                shutdown_render_host();
                KP_LOG("EngineLog", LOG_LEVEL_ERROR,
                       "Render thread failed after startup: %s", error.what());
            }
            catch (...)
            {
                signal_render_start(false, "unknown render startup exception");
                {
                    std::lock_guard<std::mutex> lock(render_promotion_mutex_);
                    render_promotion_diagnostic_ = "unknown render startup exception";
                    render_promotion_finished_ = true;
                }
                render_promotion_cv_.notify_all();
                {
                    std::lock_guard<std::mutex> lock(presentation_promotion_mutex_);
                    presentation_promotion_succeeded_ = false;
                    presentation_promotion_diagnostic_ = "unknown render startup exception";
                    presentation_promotion_finished_ = true;
                }
                presentation_promotion_cv_.notify_all();
                shutdown_requested_.store(true, std::memory_order_release);
                PublishStartupDecision(StartupDecision::Abort);
                if (presentation_ready_signaled)
                {
                    WaitForStartupAccessToEnd();
                }
                else
                {
                    EndStartupAccess();
                }
                clear_context();
                shutdown_render_host();
                KP_LOG("EngineLog", LOG_LEVEL_ERROR,
                       "Render thread failed after startup: unknown exception");
            }
        }

        void Engine::RenderViewerThreadFunc()
        {
            bool start_signaled = false;
            const auto signal_start = [this, &start_signaled](bool succeeded,
                                                               const char *diagnostic) noexcept
            {
                if (start_signaled)
                {
                    return;
                }
                {
                    std::lock_guard<std::mutex> lock(render_start_mutex_);
                    render_start_succeeded_ = succeeded;
                    render_start_diagnostic_ = diagnostic != nullptr ? diagnostic : "";
                    is_render_thread_loaded_ = true;
                    start_signaled = true;
                }
                render_start_cv_.notify_all();
            };

            try
            {
                std::string diagnostic;
                if (!application_host_ || !application_host_->Initialize(*this, diagnostic))
                {
                    if (application_host_)
                    {
                        application_host_->ShutdownRenderThread();
                    }
                    signal_start(false, diagnostic.c_str());
                    shutdown_requested_.store(true, std::memory_order_release);
                    EndStartupAccess();
                    return;
                }
                if (global_runtime_context.AreSceneServicesInitialized())
                {
                    diagnostic =
                        application_mode_ + " initialized Scene3D services unexpectedly";
                    application_host_->ShutdownRenderThread();
                    signal_start(false, diagnostic.c_str());
                    shutdown_requested_.store(true, std::memory_order_release);
                    EndStartupAccess();
                    return;
                }
                global_runtime_context.render_thread_id_ = std::this_thread::get_id();
                startup_coordinator_.SetPhase(StartupPhase::PresentationReady,
                                              application_mode_ + " presentation ready");
                signal_start(true, "");

                while (!shutdown_requested_.load(std::memory_order_acquire))
                {
                    {
                        std::unique_lock<std::mutex> lock(game_ready_mutex_);
                        game_ready_cv_.wait(lock, [this]
                                            {
                                                return is_game_thread_loaded_ ||
                                                       shutdown_requested_.load(
                                                           std::memory_order_acquire);
                                            });
                        is_game_thread_loaded_ = false;
                    }
                    if (shutdown_requested_.load(std::memory_order_acquire))
                    {
                        break;
                    }
                    // A resize queued by a Runtime command is applied here: the
                    // window belongs to the render thread, and this is its frame
                    // boundary, outside any frame bracket.
                    ApplyQueuedWindowResize();
                    // Standalone viewers do not pass through RenderTick(), so
                    // flush their in-memory diagnostics from this loop too.
                    global_runtime_context.log_system_->Tick(1.0f / target_fps);
                    if (!application_host_->RecordFrame(diagnostic))
                    {
                        KP_LOG("EngineLog", LOG_LEVEL_ERROR,
                               "%s frame failed: %s", application_mode_.c_str(), diagnostic.c_str());
                        shutdown_requested_.store(true, std::memory_order_release);
                        break;
                    }
                    if (application_host_->ShouldClose())
                    {
                        shutdown_requested_.store(true, std::memory_order_release);
                        break;
                    }
                }
                WaitForStartupAccessToEnd();
                application_host_->ShutdownRenderThread();
            }
            catch (const std::exception &error)
            {
                signal_start(false, error.what());
                KP_LOG("EngineLog", LOG_LEVEL_ERROR,
                       "%s render thread failed: %s", application_mode_.c_str(), error.what());
                shutdown_requested_.store(true, std::memory_order_release);
                EndStartupAccess();
                if (application_host_)
                {
                    application_host_->ShutdownRenderThread();
                }
            }
            catch (...)
            {
                signal_start(false, "unknown standalone viewer render thread exception");
                shutdown_requested_.store(true, std::memory_order_release);
                EndStartupAccess();
                if (application_host_)
                {
                    application_host_->ShutdownRenderThread();
                }
            }
        }

        void Engine::RenderTick()
        {
            using clock = std::chrono::steady_clock;
            const auto tick_started = clock::now();

            // Consume the game thread's produced frame. The game thread paces at
            // target_fps, so this blocking wait wakes ~once per frame.
            const auto game_wait_started = tick_started;
            {
                std::unique_lock<std::mutex> lock(game_ready_mutex_);
                game_ready_cv_.wait(lock, [this]
                                    { return is_game_thread_loaded_; });
                is_game_thread_loaded_ = false;
            }
            const auto game_wait_finished = clock::now();

            float delta_time = CalculateDeltaTime();

            const auto render_work_started = clock::now();
            const double target_frame_time = 1.0 / target_fps;
            auto frame_start = clock::now();

            float delta = 1.f / target_fps;
            global_runtime_context.log_system_->Tick(delta);
            global_runtime_context.window_system_->ApplyQueuedFullscreenRequest();
            const bool frame_began = global_runtime_context.render_system_->BeginFrame(delta);
            switch (ClassifyRenderFrameBegin(
                frame_began, global_runtime_context.render_system_->GetLifecycleState()))
            {
            case RenderFrameBeginDisposition::Record:
                break;
            case RenderFrameBeginDisposition::SkipRecoverable:
            {
                // A backend may legitimately skip a frame while rebuilding its
                // swapchain. Do not construct ImGui, record a terminal pass, or
                // present an unrelated buffer without an active Render bracket.
                global_runtime_context.window_system_->PollEvents();
                const auto frame_finished = clock::now();
                {
                    std::lock_guard<std::mutex> lock(frame_loop_metrics_mutex_);
                    frame_loop_metrics_.frame_total_ms =
                        std::chrono::duration<double, std::milli>(frame_finished - tick_started)
                            .count();
                    frame_loop_metrics_.game_wait_ms =
                        std::chrono::duration<double, std::milli>(
                            game_wait_finished - game_wait_started)
                            .count();
                    frame_loop_metrics_.render_work_ms =
                        std::chrono::duration<double, std::milli>(
                            frame_finished - render_work_started)
                            .count();
                    frame_loop_metrics_.frame_pacing_ms = 0.0;
                }
                return;
            }
            case RenderFrameBeginDisposition::Fatal:
                throw std::runtime_error(
                    "Render frame begin failed: " +
                    global_runtime_context.render_system_->GetLastDiagnostic());
            }

            if (application_host_ != nullptr)
            {
                std::string diagnostic;
                // See the viewer path: a command-queued resize is applied on the
                // render thread at the frame boundary.
                ApplyQueuedWindowResize();
                if (!application_host_->RecordFrame(diagnostic))
                {
                    throw std::runtime_error("Application host frame recording failed: " +
                                             diagnostic);
                }
            }

            // Polling must precede application presentation frame construction.
            // RenderSystem owns the terminal pass position; the application host
            // supplies any optional presentation without a Render dependency on it.
            global_runtime_context.window_system_->PollEvents();
            std::string presentation_diagnostic;
            bool presentation_succeeded = false;
            const bool composite_succeeded =
                global_runtime_context.render_system_->ExecuteEditorCompositePass(
                    [this, &presentation_succeeded, &presentation_diagnostic]
                    {
                        presentation_succeeded = application_host_ != nullptr &&
                            application_host_->RenderPresentation(presentation_diagnostic);
                    });
            if (!composite_succeeded && !UsesHostPresentation())
            {
                presentation_succeeded = application_host_ != nullptr &&
                    application_host_->RenderPresentation(presentation_diagnostic);
            }
            if ((!composite_succeeded && UsesHostPresentation()) || !presentation_succeeded)
            {
                throw std::runtime_error(
                    std::string(application_host_ != nullptr
                                    ? application_host_->Name()
                                    : "Application") +
                    " presentation failed: " + presentation_diagnostic);
            }
            const bool frame_ended = global_runtime_context.render_system_->EndFrame();
            FinishPresentation(frame_ended);

            auto frame_end = clock::now();
            std::chrono::duration<double> elapsed = frame_end - frame_start;
            double sleep_seconds = target_frame_time - elapsed.count();

            double frame_pacing_ms = 0.0;
            if (sleep_seconds > 0.0)
            {
                const auto pacing_started = clock::now();
                std::this_thread::sleep_for(std::chrono::duration<double>(sleep_seconds));
                frame_pacing_ms =
                    std::chrono::duration<double, std::milli>(clock::now() - pacing_started)
                        .count();
            }
            const auto tick_finished = clock::now();
            {
                std::lock_guard<std::mutex> lock(frame_loop_metrics_mutex_);
                frame_loop_metrics_.frame_total_ms =
                    std::chrono::duration<double, std::milli>(tick_finished - tick_started)
                        .count();
                frame_loop_metrics_.game_wait_ms =
                    std::chrono::duration<double, std::milli>(
                        game_wait_finished - game_wait_started)
                        .count();
                frame_loop_metrics_.render_work_ms =
                    std::chrono::duration<double, std::milli>(tick_finished - render_work_started)
                        .count() - frame_pacing_ms;
                frame_loop_metrics_.frame_pacing_ms = frame_pacing_ms;
            }
        }

        bool Engine::RenderLoadingTick()
        {
            const float delta = 1.0f / static_cast<float>(target_fps);
            const bool frame_began = global_runtime_context.render_system_->BeginFrame(delta);
            switch (ClassifyRenderFrameBegin(
                frame_began, global_runtime_context.render_system_->GetLifecycleState()))
            {
            case RenderFrameBeginDisposition::Record:
                break;
            case RenderFrameBeginDisposition::SkipRecoverable:
                global_runtime_context.window_system_->PollEvents();
                return false;
            case RenderFrameBeginDisposition::Fatal:
                throw std::runtime_error(
                    "Render frame begin failed: " +
                    global_runtime_context.render_system_->GetLastDiagnostic());
            }
            global_runtime_context.window_system_->PollEvents();
            if (!UsesHostPresentation())
            {
                std::string diagnostic;
                bool presentation_succeeded = false;
                if (!global_runtime_context.render_system_->ExecuteEditorCompositePass(
                        [this, &presentation_succeeded, &diagnostic]
                        {
                            presentation_succeeded = application_host_ != nullptr &&
                                application_host_->RenderPresentation(diagnostic);
                        }))
                {
                    presentation_succeeded = application_host_ != nullptr &&
                        application_host_->RenderPresentation(diagnostic);
                }
                if (!presentation_succeeded)
                    throw std::runtime_error("Application loading presentation failed: " +
                                             diagnostic);
            }
            if (!global_runtime_context.render_system_->EndFrame())
            {
                throw std::runtime_error("Loading frame could not be closed");
            }
            FinishPresentation(true);
            return true;
        }

        void Engine::FinishPresentation(const bool frame_ended)
        {
            if (!frame_ended)
            {
                return;
            }

            global_runtime_context.render_system_->CompletePendingWindowCapture();
            if (global_runtime_context.graphics_api_type_ == GraphicsAPIType::GRAPHICS_API_OPENGL)
            {
                const auto swap_started = std::chrono::steady_clock::now();
                global_runtime_context.window_system_->SwapBuffers();
                global_runtime_context.render_system_->RecordPresentationTime(
                    std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - swap_started)
                        .count());
            }
        }

        void Engine::CalculateFPS(float delta_time)
        {
            frame_count++;
            if (frame_count == 1)
            {
                avg_time_cost = delta_time;
            }
            else
            {
                avg_time_cost = (1.f - fps_alpha) * avg_time_cost + fps_alpha * delta_time;
            }
            measured_fps = static_cast<int>(1.f / avg_time_cost);
        }

        float Engine::CalculateDeltaTime()
        {
            std::chrono::steady_clock::time_point current_time{std::chrono::steady_clock::now()};

            std::chrono::duration<float> duration = std::chrono::duration_cast<std::chrono::duration<float>>(current_time - last_time);

            last_time = current_time;
            float delta_time = duration.count();
            CalculateFPS(delta_time);

            return delta_time;
        }

    }
}
