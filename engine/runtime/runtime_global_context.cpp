#include "runtime_global_context.h"
#include <limits>
#include <cstdint>
#include "asset/asset_manager.h"
#include "asset/asset_catalog_snapshot_provider.h"
#include "asset/level.h"
#include "config/path.h"
#include "level/level_instance.h"
#include "screenshot/runtime_screenshot_service.h"
#include "screenshot/screenshot_command_provider.h"
#include "window/window_system.h"
#include "window/window_command_provider.h"
#include "gameplay_command/gameplay_command_provider.h"
#include "platform/memory_stats_sampler.h"
#include "render/render_system.h"
#include "render/settings/render_settings.h"
#include "render_asset_preparer.h"
#include "settings/settings_store.h"
#include "settings/runtime_settings_editor_access.h"
#include "render/command/render_command_provider.h"
#include "pipeline_workflow/pipeline_workflow.h"
#include "render/command/pipeline_workflow_commands.h"
#include "level/level_command_provider.h"
#include "gameplay/factory/directional_light_actor_factory.h"
#include "gameplay/factory/point_light_actor_factory.h"
#include "gameplay/factory/spot_light_actor_factory.h"
#include "gameplay/factory/camera_actor_factory.h"
#include "gameplay/factory/static_mesh_actor_factory.h"
#include "gameplay/controller/player_controller.h"
#include "gameplay/reflection/gameplay_reflection.h"
#include "gameplay/editor_bridge/gameplay_editor_bridge.h"
#include "gameplay/world/gameplay_world.h"
#include "reflection/entt/entt_reflection_registry.h"
#include "reflection/reflection_system.h"
#include "log/log_system.h"
#include "log/logger.h"
#include "input/input_context.h"
#include "input/input_system.h"
#include "script/lua/lua_vm.h"
#include "script/command/lua_command_bridge.h"

#include <utility>
#include <stdexcept>
#include <filesystem>
#include <cmath>
#include <algorithm>

namespace kpengine
{
    namespace runtime
    {

        RuntimeContext global_runtime_context;

        RuntimeContext::RuntimeContext() :
        graphics_api_type_(GraphicsAPIType::GRAPHICS_API_VULKAN)
        {
        }

        settings::ISettingsEditorAccess *RuntimeContext::GetSettingsEditorAccess() noexcept
        {
            return settings_editor_access_.get();
        }

        settings::EditorPresentationSettingsSnapshot
        RuntimeContext::GetEditorPresentationSettings() const
        {
            return editor_presentation_settings_provider_ != nullptr
                ? editor_presentation_settings_provider_->Snapshot()
                : settings::EditorPresentationSettingsSnapshot{};
        }

        void RuntimeContext::InitializeSettings()
        {
            if (settings_registry_ != nullptr)
            {
                return;
            }

            auto registry = std::make_unique<settings::SettingsRegistry>();
            const settings::SettingsResult registration =
                render::RegisterRenderSettings(*registry);
            if (!registration)
            {
                throw std::runtime_error(
                    "Could not register Render settings: " + registration.diagnostic);
            }
            const settings::SettingsResult editor_registration =
                settings::RegisterEditorPresentationSettings(*registry);
            if (!editor_registration)
            {
                throw std::runtime_error(
                    "Could not register Editor appearance settings: " +
                    editor_registration.diagnostic);
            }
            if (const settings::SettingsResult sealed = registry->Seal(); !sealed)
            {
                throw std::runtime_error(
                    "Could not seal Runtime settings: " + sealed.diagnostic);
            }

            auto project_store = std::make_unique<settings::SettingsStore>(
                project_root / "config/project_settings.json",
                settings::SettingSaveScope::Project);
            auto user_store = std::make_unique<settings::SettingsStore>(
                project_root / "save/settings/user_settings.json",
                settings::SettingSaveScope::User);
            const settings::SettingsStoreResult project_load = project_store->Load(*registry);
            const settings::SettingsStoreResult user_load = user_store->Load(*registry);
            if (!project_load)
            {
                KP_LOG("RuntimeLog", LOG_LEVEL_WARNING,
                       "Project settings unavailable; defaults apply: %s",
                       project_load.diagnostic.c_str());
            }
            if (!user_load)
            {
                KP_LOG("RuntimeLog", LOG_LEVEL_WARNING,
                       "User settings unavailable; lower layers apply: %s",
                       user_load.diagnostic.c_str());
            }

            const settings::SettingsResult project_values = registry->SetPersistentOverrides(
                settings::SettingSaveScope::Project,
                project_store->GetSnapshot().overrides);
            if (!project_values)
            {
                throw std::runtime_error(
                    "Could not resolve project settings: " + project_values.diagnostic);
            }
            const settings::SettingsResult user_values = registry->SetPersistentOverrides(
                settings::SettingSaveScope::User,
                user_store->GetSnapshot().overrides);
            if (!user_values)
            {
                throw std::runtime_error(
                    "Could not resolve user settings: " + user_values.diagnostic);
            }
            if (!pending_session_settings_overrides_.empty())
            {
                const settings::SettingsResult session_values =
                    registry->SetSessionOverrides(pending_session_settings_overrides_);
                if (!session_values)
                {
                    throw std::runtime_error(
                        "Could not resolve launch settings: " + session_values.diagnostic);
                }
            }

            settings_registry_ = std::move(registry);
            project_settings_store_ = std::move(project_store);
            user_settings_store_ = std::move(user_store);
            settings_editor_access_ = std::make_unique<settings::RuntimeSettingsEditorAccess>(
                *settings_registry_, *project_settings_store_, *user_settings_store_);
            editor_presentation_settings_provider_ =
                std::make_unique<settings::EditorPresentationSettingsProvider>();
            editor_presentation_settings_provider_->Initialize(
                settings_registry_->GetResolvedSnapshot());
            auto editor_presentation_binding = settings_registry_->BindProvider(
                settings::kEditorAppearanceSection,
                *editor_presentation_settings_provider_);
            if (!editor_presentation_binding)
            {
                editor_presentation_settings_provider_.reset();
                throw std::runtime_error(
                    "Could not bind Editor appearance settings provider: " +
                    editor_presentation_binding.result.diagnostic);
            }
            editor_presentation_settings_registration_ =
                std::move(editor_presentation_binding.registration);
            pending_session_settings_overrides_.clear();
        }

        settings::SettingsResult RuntimeContext::SetSessionSettingsOverrides(
            settings::SettingsLayerOverrides overrides)
        {
            if (settings_registry_ == nullptr)
            {
                pending_session_settings_overrides_ = std::move(overrides);
                return {};
            }
            const settings::SettingsResult result =
                settings_registry_->SetSessionOverrides(std::move(overrides));
            if (result && editor_presentation_settings_provider_ != nullptr)
                editor_presentation_settings_provider_->Initialize(
                    settings_registry_->GetResolvedSnapshot());
            return result;
        }

        settings::SettingsLayerOverrides RuntimeContext::GetSessionSettingsOverrides() const
        {
            return settings_registry_ != nullptr
                       ? settings_registry_->GetSessionOverrides()
                       : pending_session_settings_overrides_;
        }

        command::CommandResult RuntimeContext::SubmitRenderSettingsCommandEdit(
            const std::string_view section_key,
            settings::SettingValues changed_values,
            const command::CommandContext &context,
            std::optional<render::PathTraceOutputProbe> output_probe)
        {
            if (settings_registry_ == nullptr)
            {
                return {command::CommandStatus::Failed,
                        "Runtime settings registry is unavailable", context.request_id, {}};
            }

            const settings::SettingsResolvedSnapshot snapshot =
                settings_registry_->GetResolvedSnapshot();
            const auto section = std::find_if(
                snapshot.sections.begin(), snapshot.sections.end(),
                [section_key](const settings::ResolvedSettingsSection &candidate)
                {
                    return candidate.key == section_key;
                });
            if (section == snapshot.sections.end())
            {
                return {command::CommandStatus::Failed,
                        "Render settings section is unavailable", context.request_id, {}};
            }

            settings::SettingsEditResult edit = settings_registry_->SubmitEdit(
                section_key, section->revision, std::move(changed_values),
                settings::SettingsEditOrigin::Command);
            if (edit.status == settings::SettingsEditStatus::Pending)
            {
                if (!context.complete)
                {
                    return {command::CommandStatus::Failed,
                            "asynchronous settings command has no completion channel",
                            context.request_id, {}};
                }
                pending_settings_commands_.emplace(
                    edit.request_id,
                    PendingSettingsCommand{context.complete, output_probe,
                                           context.request_id});
                return {command::CommandStatus::Pending,
                        "Render settings are pending safe-frame application",
                        context.request_id,
                        {{"settings_request_id", edit.request_id}}};
            }

            switch (edit.status)
            {
            case settings::SettingsEditStatus::RestartRequired:
                return {command::CommandStatus::Success,
                        "Render setting accepted for the next launch",
                        context.request_id,
                        {{"settings_status", std::string{"restart_required"}}}};
            case settings::SettingsEditStatus::Busy:
                return {command::CommandStatus::Busy, edit.diagnostic,
                        context.request_id, {}};
            case settings::SettingsEditStatus::StaleRevision:
                return {command::CommandStatus::Busy, edit.diagnostic,
                        context.request_id, {}};
            case settings::SettingsEditStatus::ProviderUnavailable:
                return {command::CommandStatus::Failed, edit.diagnostic,
                        context.request_id, {}};
            case settings::SettingsEditStatus::InvalidValues:
                return {command::CommandStatus::InvalidArguments, edit.diagnostic,
                        context.request_id, {}};
            case settings::SettingsEditStatus::Rejected:
            case settings::SettingsEditStatus::Superseded:
            case settings::SettingsEditStatus::Cancelled:
                return {command::CommandStatus::Failed,
                        edit.diagnostic.empty() ? "Render settings edit was not applied"
                                                : edit.diagnostic,
                        context.request_id, {}};
            case settings::SettingsEditStatus::Pending:
            case settings::SettingsEditStatus::Applied:
                break;
            }
            return {command::CommandStatus::Failed,
                    "unexpected Render settings edit state", context.request_id, {}};
        }

        void RuntimeContext::PumpSettingsProviders()
        {
            if (settings_registry_ == nullptr)
            {
                return;
            }
            settings_registry_->PumpProviders();
            if (settings_editor_access_)
            {
                settings_editor_access_->PumpGameLane();
            }
            for (auto pending = pending_settings_commands_.begin();
                 pending != pending_settings_commands_.end();)
            {
                const std::optional<settings::SettingsEditResult> edit =
                    settings_registry_->GetEditResult(pending->first);
                if (!edit || edit->status == settings::SettingsEditStatus::Pending)
                {
                    ++pending;
                    continue;
                }

                PendingSettingsCommand command = std::move(pending->second);
                pending = pending_settings_commands_.erase(pending);
                if (edit->status == settings::SettingsEditStatus::Applied &&
                    command.output_probe.has_value())
                {
                    if (render_system_ == nullptr)
                    {
                        command.complete({command::CommandStatus::Failed,
                                          "RenderSystem is unavailable for the probe update",
                                          command.command_request_id, {}});
                        continue;
                    }
                    render::PathTraceSettings path_settings =
                        render_system_->GetRequestedPathTraceSettings();
                    path_settings.output_probe = *command.output_probe;
                    const uint64_t command_request_id = command.command_request_id;
                    auto complete = command.complete;
                    const bool queued = render_system_->RequestPathTraceSettings(
                        path_settings,
                        [complete = std::move(complete), command_request_id](
                            render::PathTraceSettingsApplyResult result) mutable
                        {
                            const bool applied = result.outcome ==
                                render::PathTraceSettingsApplyOutcome::Applied;
                            complete({applied ? command::CommandStatus::Success
                                              : command::CommandStatus::Cancelled,
                                      applied ? "Render settings applied; probe updated"
                                              : "probe update was superseded or cancelled",
                                      command_request_id,
                                      {{"settings_status", std::string{
                                          applied ? "applied" : "not_applied"}}}});
                        });
                    if (!queued)
                    {
                        command.complete({command::CommandStatus::Failed,
                                          "Render rejected the transient probe update",
                                          command.command_request_id, {}});
                    }
                    continue;
                }

                const bool applied = edit->status == settings::SettingsEditStatus::Applied;
                const command::CommandStatus status = applied
                    ? command::CommandStatus::Success
                    : (edit->status == settings::SettingsEditStatus::Busy ||
                       edit->status == settings::SettingsEditStatus::StaleRevision)
                          ? command::CommandStatus::Busy
                          : (edit->status == settings::SettingsEditStatus::Cancelled ||
                             edit->status == settings::SettingsEditStatus::Superseded)
                                ? command::CommandStatus::Cancelled
                                : command::CommandStatus::Failed;
                command.complete({status,
                    applied ? "Render settings applied at the safe frame boundary"
                            : edit->diagnostic,
                    command.command_request_id,
                    {{"settings_status", std::string{applied ? "applied" : "not_applied"}}}});
            }
        }

        void RuntimeContext::InitializeSceneServices()
        {
            if (render_system_ != nullptr)
            {
                return;
            }

            InitializeSettings();

            window_system_ = WindowSystem::CreateWindowSystem(WindowAPIType::WINDOW_API_GLFW);
            render_system_ = std::make_unique<render::RenderSystem>();
            InitializeCommandServices();
            reflection_system_ = std::make_unique<reflection::ReflectionSystem>();
            gameplay_world_ = std::make_unique<gameplay::GameplayWorld>(
                render_system_->GetRenderableSourceSink(),
                render_system_->GetLightSourceSink(),
                render_system_->GetCameraSourceSink(),
                render_system_->GetParticleSourceSink());
            if (command_registry_ != nullptr)
            {
                GameplayCommandRegistrationResult gameplay_commands =
                    RegisterGameplayCommands(*command_registry_, [this]()
                    {
                        return gameplay_world_.get();
                    });
                if (!gameplay_commands.IsSuccess())
                {
                    throw std::runtime_error(
                        "Could not register Gameplay commands: " +
                        gameplay_commands.diagnostic);
                }
                gameplay_command_registrations_ =
                    std::move(gameplay_commands.registrations);
            }
            level_instance_ = std::make_unique<LevelInstance>(
                asset::AssetManager::GetInstance(), *gameplay_world_, LevelActorFactorySet{},
                render_system_->GetEnvironmentSourceSink());
            if (command_registry_ != nullptr)
            {
                auto level_commands = RegisterLevelCommands(*command_registry_, [this]
                {
                    const StartupResult result = ReloadStartupLevel();
                    return LevelReloadResult{result.success, result.diagnostic};
                });
                if (!level_commands.IsSuccess())
                    throw std::runtime_error("Could not register Level commands: " + level_commands.diagnostic);
                level_reload_command_registration_ = std::move(level_commands.registration);

                auto render_commands = render::RegisterRenderCommands(
                    *command_registry_, [this] { return render_system_.get(); },
                    [this](std::string_view section, settings::SettingValues values,
                           const command::CommandContext &context,
                           std::optional<render::PathTraceOutputProbe> output_probe)
                    {
                        return SubmitRenderSettingsCommandEdit(
                            section, std::move(values), context, output_probe);
                    });
                if (!render_commands.IsSuccess())
                    throw std::runtime_error("Could not register Render commands: " + render_commands.diagnostic);
                render_command_registrations_ = std::move(render_commands.registrations);
            }
            // The Asset-owned catalog boundary the Editor's browser reads through. Its
            // config is left empty on purpose: the provider already resolves an empty
            // database path to <asset>/.archive/archive.sqlite3 and derives the archive
            // root from it, so naming a path here could only get that wrong. Constructing
            // it opens nothing — the first CaptureAssetCatalog() is what reads.
            asset_catalog_provider_ = std::make_unique<asset::AssetCatalogSnapshotProvider>(
                asset::AssetManager::GetInstance(), asset::AssetCatalogProviderConfig{});
            log_system_ = std::make_unique<LogSystem>();
            input_system_ = std::make_unique<input::InputSystem>();
            lua_vm_ = std::make_unique<::kpengine::script::lua::LuaVM>();
            memory_sampler_ = MemoryStatsSampler::CreateMemoryStatsSampler(
                PlatformType::PLATFORM_WINDOWS);
        }

        void RuntimeContext::EnsureSceneServices()
        {
            InitializeSceneServices();
        }

        void RuntimeContext::InitializeCommandServices()
        {
            if (command_registry_ != nullptr)
            {
                return;
            }
            command_registry_ = std::make_unique<command::CommandRegistry>();
            PipelineWorkflowOptions pipeline_options;
            pipeline_options.live_execute = [this](std::string_view request, std::shared_ptr<const data::PipelineArtifact> artifact) {
                if (!render_system_) return std::string{"{\"status\":\"rejected\",\"code\":\"renderer_unavailable\"}"};
                return render_system_->ExecutePipelineTransaction(request, std::move(artifact));
            };
            auto workflow = std::make_shared<PipelineWorkflow>(std::move(pipeline_options));
            auto pipeline_commands = render::RegisterPipelineWorkflowCommands(*command_registry_,
                [workflow](std::string_view request) { return workflow->Execute(request); });
            if (!pipeline_commands.succeeded)
                throw std::runtime_error("Could not register pipeline workflow: " + pipeline_commands.diagnostic);
            pipeline_workflow_registrations_ = std::move(pipeline_commands.registrations);

            // Resolved per dispatch: a standalone host creates its window on the
            // render thread, so the host answer is null until that thread has
            // run, and Runtime's shared window is the Scene3D answer.
            const auto resolver = [this]() -> WindowSystem *
            {
                if (host_window_resolver_)
                {
                    if (WindowSystem *host_window = host_window_resolver_())
                    {
                        return host_window;
                    }
                }
                return window_system_.get();
            };

            command::CommandRegistrationResult registration =
                RegisterWindowCommands(*command_registry_, resolver);
            if (!registration.IsSuccess())
            {
                KP_LOG("RuntimeLog", LOG_LEVEL_ERROR,
                       "Could not register window commands: %s",
                       registration.diagnostic.c_str());
            }
            else
            {
                window_command_registration_ = std::move(registration.registration);
            }

            // The host's own providers are registered here rather than by the
            // host itself: the registry is created before the agent transport
            // starts, and a host that registered later would be writing to a
            // registry that is already answering list/execute on another thread.
            if (host_command_registrar_)
            {
                std::string host_diagnostic;
                if (!host_command_registrar_(*command_registry_, host_diagnostic))
                {
                    KP_LOG("RuntimeLog", LOG_LEVEL_ERROR,
                           "Could not register host commands: %s",
                           host_diagnostic.c_str());
                }
            }
        }

        void RuntimeContext::Initialize()
        {
            InitializeSettings();
            EnsureSceneServices();
            const StartupResult reflection = InitializeReflection();
            if (!reflection)
            {
                throw std::runtime_error(reflection.diagnostic);
            }
            InitializePresentation();
            const StartupResult promotion = PromoteRenderAssets();
            if (!promotion)
            {
                throw std::runtime_error(promotion.diagnostic);
            }
        }

        RuntimeContext::StartupResult RuntimeContext::InitializeReflection()
        {
            EnsureSceneServices();
            if (!reflection_system_)
            {
                reflection_system_ = std::make_unique<reflection::ReflectionSystem>();
            }
            if (reflection_system_->GetState() != reflection::ReflectionSystem::State::Frozen)
            {
                const reflection::ReflectionResult result =
                    reflection_system_->Initialize({gameplay::RegisterGameplayReflection});
                if (!result)
                {
                    return {false, "Runtime reflection initialization failed: " + result.diagnostic};
                }
            }

            if (!gameplay_world_)
            {
                return {false, "GameplayWorld is unavailable for the editor bridge"};
            }

            if (!gameplay_editor_bridge_)
            {
                const reflection::IReflectionCatalog *const catalog =
                    reflection_system_->GetCatalog();
                const reflection::IReflectionAccess *const access =
                    reflection_system_->GetAccess();
                if (catalog == nullptr || access == nullptr)
                {
                    return {false, "Reflection capabilities are unavailable for the editor bridge"};
                }

                auto bridge = std::make_unique<gameplay::GameplayEditorBridge>(
                    *gameplay_world_, *catalog, *access);
                const reflection::ReflectionResult bridge_result = bridge->Initialize();
                if (!bridge_result)
                {
                    return {false, "Gameplay editor bridge initialization failed: " +
                                       bridge_result.diagnostic};
                }
                gameplay_editor_bridge_ = std::move(bridge);
            }
            return {true, {}};
        }

        void RuntimeContext::InitializePresentation()
        {
            InitializeSettings();
            EnsureSceneServices();
            WindowCreateInfo window_create_info{};
            window_create_info.width = 1920;
            window_create_info.height = 1080;
            window_create_info.title = "KimPeanut Engine";

            window_create_info.graphics_api_type = graphics_api_type_;
            window_create_info.vsync = vsync_;
            window_system_->Initialize(window_create_info);

            // Window callbacks are translated into the Runtime input boundary
            // before the Editor/ImGui layer is initialized. Editor tools may
            // then register listeners without touching GLFW callbacks directly.
            input_system_->Initialize();
            input_system_->BindMouseButtonEvent(window_system_->mouse_button_event_dispatcher_);
            input_system_->BindKeyEvent(window_system_->key_event_dispatcher_);
            input_system_->BindCursorEvent(window_system_->cursor_event_dispatcher_);
            input_system_->BindScrollEvent(window_system_->scroll_event_dispatcher_);
            input_system_->BindGamepadEvent(window_system_->gamepad_event_dispatcher_);

            lua_vm_->Initialize();

            render::RenderSystemInitInfo render_init_info{};
            render_init_info.api_type = graphics_api_type_;
            const settings::SettingsResolvedSnapshot settings_snapshot =
                settings_registry_->GetResolvedSnapshot();
            if (!render::ResolveRenderStartupSettings(
                    settings_snapshot, render_init_info.ray_tracing_enabled))
            {
                throw std::runtime_error("Resolved Render startup settings are unavailable");
            }
            render_init_info.path_trace_settings = render::ResolvePathTraceSettings(
                settings_snapshot, render::PathTraceSettings{});
            render_init_info.screen_space_ao_settings =
                render::ResolveScreenSpaceAoSettings(settings_snapshot);
            render_init_info.temporal_aa_settings =
                render::ResolveTemporalAaSettings(settings_snapshot);
            render_init_info.height_fog_settings =
                render::ResolveHeightFogSettings(settings_snapshot);
            render_init_info.native_window = window_system_->GetNativeHandle();
            render_init_info.resize_dispatcher = &window_system_->resize_event_dispatcher_;
            render_init_info.window_capture = [this]()
            {
                render::CaptureResult result{};
                if (!window_system_)
                {
                    result.status = render::CaptureResultStatus::Unavailable;
                    result.diagnostic = "Runtime window system is unavailable";
                    return result;
                }

                WindowCaptureResult capture = window_system_->CaptureWindow();
                if (!capture.IsSuccess())
                {
                    result.status = render::CaptureResultStatus::Unavailable;
                    result.diagnostic = std::move(capture.diagnostic);
                    return result;
                }

                result.status = render::CaptureResultStatus::Captured;
                result.image.width = capture.width;
                result.image.height = capture.height;
                result.image.rgba8_pixels = std::move(capture.rgba8_pixels);
                return result;
            };
            const render::RenderSystemInitResult render_init_result =
                render_system_->InitializePresentation(render_init_info);
            if (!render_init_result)
            {
                throw std::runtime_error("RenderSystem initialization failed: " +
                                         render_init_result.diagnostic);
            }
            render_settings_provider_ =
                std::make_unique<render::RenderSettingsProvider>(*render_system_);
            for (const char *section_key : {"render.path_tracing",
                                            "render.screen_space_ao",
                                            "render.temporal_aa",
                                            "render.height_fog"})
            {
                settings::SettingsProviderBindResult provider_binding =
                    settings_registry_->BindProvider(section_key,
                                                     *render_settings_provider_);
                if (!provider_binding)
                {
                    render_settings_registrations_.clear();
                    render_settings_provider_.reset();
                    throw std::runtime_error(
                        "Could not bind Render settings provider for '" +
                        std::string{section_key} + "': " +
                        provider_binding.result.diagnostic);
                }
                render_settings_registrations_.push_back(
                    std::move(provider_binding.registration));
            }
        }

        RuntimeContext::StartupResult RuntimeContext::PromoteRenderAssets()
        {
            EnsureSceneServices();
            if (!prepared_render_assets_)
            {
                return {false, "Render asset catalog must be prepared before scene promotion"};
            }
            const render::RenderSystemInitResult render_init_result =
                render_system_->PromoteToScene(prepared_render_assets_);
            if (!render_init_result)
            {
                return {false, "RenderSystem scene promotion failed: " +
                                   render_init_result.diagnostic};
            }
            if (render_system_->GetRenderCaptureService() != nullptr)
            {
                screenshot_service_ = std::make_shared<RuntimeScreenshotService>([this] {
                    return render_system_ ? render_system_->GetRenderCaptureService() : nullptr;
                });
                command::CommandRegistrationResult registration =
                    kpengine::render::RegisterRenderScreenshotCommand(*command_registry_, kpengine::runtime::MakeRenderScreenshotSubmit(screenshot_service_));
                if (!registration.IsSuccess())
                {
                    KP_LOG("RuntimeLog", LOG_LEVEL_ERROR,
                           "Could not register render.screenshot: %s",
                           registration.diagnostic.c_str());
                }
                else
                {
                    screenshot_command_registration_ =
                        std::move(registration.registration);
                }
                command::CommandRegistrationResult glfw_capture_registration =
                    kpengine::runtime::RegisterWindowScreenshotCommand(*command_registry_, kpengine::runtime::MakeWindowScreenshotSubmit([this] {
                        return screenshot_service_.get();
                    }));
                if (!glfw_capture_registration.IsSuccess())
                {
                    KP_LOG("RuntimeLog", LOG_LEVEL_ERROR,
                           "Could not register window.screenshot: %s",
                           glfw_capture_registration.diagnostic.c_str());
                }
                else
                {
                    glfw_window_capture_command_registration_ =
                        std::move(glfw_capture_registration.registration);
                }
            }
            return {true, {}};
        }

        RuntimeContext::StartupResult RuntimeContext::ReloadStartupLevel()
        {
            if (gameplay_world_ == nullptr || level_instance_ == nullptr ||
                input_system_ == nullptr)
            {
                return {false, "Scene services are unavailable for level reload"};
            }
            if (!startup_level_asset_.IsValid() ||
                startup_level_asset_.type != asset::AssetType::KPAT_Level)
            {
                return {false, "Startup level AssetID is invalid"};
            }
            if (!level_instance_->IsActive())
            {
                return {false, "There is no active startup level to reload"};
            }
            if (!startup_controller_setup_override_ &&
                gameplay_world_->GetLocalPlayerController() == nullptr)
            {
                return {false, "Startup level reload requires a local player controller"};
            }

            gameplay_world_->SetSelectedActor(std::nullopt);
            level_instance_->Unload();
            const LevelInstanceResult level_result =
                level_instance_->Instantiate(startup_level_asset_);
            if (!level_result)
            {
                return {false, "Startup level reload failed: " + level_result.diagnostic};
            }

            const std::optional<gameplay::ActorHandle> camera_handle =
                level_instance_->GetPreferredCameraActor();
            if (!camera_handle.has_value())
            {
                level_instance_->Unload();
                return {false, "Reloaded startup level has no enabled camera"};
            }

            bool controller_ready = false;
            if (startup_controller_setup_override_)
            {
                controller_ready = startup_controller_setup_override_(
                    *gameplay_world_, input_system_.get(), *camera_handle);
            }
            else
            {
                controller_ready = gameplay_world_->GetLocalPlayerController()->Possess(
                    *camera_handle);
            }
            if (!controller_ready)
            {
                level_instance_->Unload();
                return {false, "Startup controller could not possess the reloaded camera"};
            }

            gameplay_world_->SetLocalPlayerControllerInputEnabled(
                scene_camera_control_captured_.load(std::memory_order_acquire));
            if (input_system_ != nullptr)
            {
                input_system_->SetActiveContextEnabled(
                    scene_camera_control_captured_.load(std::memory_order_acquire));
            }
            return {true, {}};
        }

        RuntimeContext::StartupResult RuntimeContext::PrepareRenderAssets()
        {
            EnsureSceneServices();
            if (!startup_level_asset_.IsValid() ||
                startup_level_asset_.type != asset::AssetType::KPAT_Level)
            {
                return {false, "startup level AssetID is invalid for render preparation"};
            }
            const RenderAssetPreparationResult result =
                RenderAssetPreparer{}.Prepare(startup_level_asset_, graphics_api_type_, {render_pipeline_path_, render_pipeline_provenance_});
            if (!result)
            {
                return {false, result.diagnostic};
            }
            prepared_render_assets_ = result.catalog;
            if (render_system_ != nullptr)
            {
                render_system_->QueueEditorPresentationAssets(prepared_render_assets_);
            }
            if (level_instance_ != nullptr)
            {
                level_instance_->SetErrorMaterialAsset(
                    asset::AssetManager::GetInstance().LoadSync(
                        GetAssetDirectory() + asset::kEngineErrorMaterialAssetPath));
            }
            return {true, {}};
        }

        RuntimeContext::StartupResult RuntimeContext::PrepareRenderAssets(
            const std::vector<asset::AssetID> &roots,
            const std::optional<render::EnvironmentSourceDesc> &environment)
        {
            EnsureSceneServices();
            const RenderAssetPreparationResult result =
                RenderAssetPreparer{}.Prepare(roots, graphics_api_type_,
                    environment.has_value() ? environment->texture_asset : asset::AssetID{},
                    {render_pipeline_path_, render_pipeline_provenance_});
            if (!result)
            {
                return {false, result.diagnostic};
            }
            prepared_render_assets_ = result.catalog;
            if (render_system_ != nullptr)
            {
                render_system_->QueueEditorPresentationAssets(prepared_render_assets_);
            }
            return {true, {}};
        }

        RuntimeContext::StartupResult RuntimeContext::QueueRenderAssetsReplacement(
            const std::vector<asset::AssetID> &roots, uint64_t &serial,
            const std::optional<render::EnvironmentSourceDesc> &environment)
        {
            const StartupResult prepared = PrepareRenderAssets(roots, environment);
            if (!prepared) return prepared;
            if (!render_system_)
            {
                return {false, "RenderSystem is unavailable for catalog replacement"};
            }
            serial = render_system_->QueuePreparedAssetsUpdate(prepared_render_assets_);
            if (serial == 0)
            {
                return {false, "RenderSystem rejected the prepared catalog replacement"};
            }
            return {true, {}};
        }

        RuntimeContext::StartupResult RuntimeContext::FinalizeGameStartup()
        {
            EnsureSceneServices();
            // The VM is initialized while the render thread owns startup, but
            // Engine calls this method on the game thread. Bind Lua commands here
            // so every Lua -> native command invocation shares the game lane.
            if (!lua_command_bridge_ && lua_vm_ && command_registry_)
            {
                lua_command_bridge_ = std::make_unique<::kpengine::runtime::script::LuaCommandBridge>(
                    *command_registry_, *lua_vm_);
                if (!lua_command_bridge_->Initialize())
                {
                    KP_LOG("RuntimeLog", LOG_LEVEL_ERROR,
                           "Could not initialize Lua command bridge");
                    lua_command_bridge_.reset();
                }
            }

            if (!gameplay_world_)
            {
                return {false, "GameplayWorld is unavailable"};
            }

            if (!startup_level_asset_.IsValid() ||
                startup_level_asset_.type != asset::AssetType::KPAT_Level)
            {
                return {false, "startup level AssetID is invalid"};
            }

            if (!level_instance_)
            {
                return {false, "LevelInstance is unavailable"};
            }
            const LevelInstanceResult level_result = level_instance_->Instantiate(startup_level_asset_);
            if (!level_result)
            {
                return {false, "startup level instantiation failed: " + level_result.diagnostic};
            }
            const std::optional<gameplay::ActorHandle> camera_handle =
                level_instance_->GetPreferredCameraActor();
            if (!camera_handle.has_value())
            {
                level_instance_->Unload();
                return {false, "startup level requires an enabled camera"};
            }

            constexpr const char *kGameplayInputContext = "Gameplay";
            if (input_system_ == nullptr)
            {
                level_instance_->Unload();
                return {false, "InputSystem is unavailable for startup controller"};
            }
            auto input_context = input_system_->GetInputContext(kGameplayInputContext);
            if (input_context == nullptr)
            {
                input_context = std::make_shared<input::InputContext>();
                input_system_->AddContext(kGameplayInputContext, input_context);
            }
            input_system_->SetActiveContext(kGameplayInputContext);

            bool controller_ready = false;
            if (startup_controller_setup_override_)
            {
                controller_ready = startup_controller_setup_override_(*gameplay_world_,
                                                                        input_system_.get(),
                                                                        *camera_handle);
            }
            else
            {
                gameplay::PlayerController *const controller =
                    gameplay_world_->CreateLocalPlayerController(input_system_.get(),
                                                                 kGameplayInputContext);
                controller_ready = controller != nullptr && controller->Possess(*camera_handle);
            }
            if (!controller_ready)
            {
                level_instance_->Unload();
                return {false, "startup camera controller could not possess the preferred camera"};
            }

            gameplay_world_->SetLocalPlayerControllerInputEnabled(
                scene_camera_control_captured_.load(std::memory_order_acquire));
            if (input_system_ != nullptr)
            {
                input_system_->SetActiveContextEnabled(
                    scene_camera_control_captured_.load(std::memory_order_acquire));
            }
            return {true, {}};
        }

        void RuntimeContext::TickGameplay(float delta_time)
        {
            if (!gameplay_world_)
            {
                return;
            }

            if (gameplay_editor_bridge_)
            {
                gameplay_editor_bridge_->PumpEdits();
            }
            if (gameplay::PlayerController *const controller =
                    gameplay_world_->GetLocalPlayerController())
            {
                controller->SetMoveSpeed(
                    scene_camera_move_speed_.load(std::memory_order_acquire));
            }
            gameplay_world_->SetLocalPlayerControllerInputEnabled(
                scene_camera_control_captured_.load(std::memory_order_acquire));
            ProcessScenePickRequests();
            gameplay_world_->Tick(delta_time);
            if (gameplay_editor_bridge_)
            {
                gameplay_editor_bridge_->PublishSnapshot();
            }
        }

        void RuntimeContext::EnqueueScenePick(const spatial::Ray &ray)
        {
            if (!ray.IsValid())
            {
                return;
            }
            std::scoped_lock lock(scene_pick_mutex_);
            pending_scene_picks_.push_back(ray);
        }

        std::optional<ScenePickResult> RuntimeContext::ConsumeScenePickResult()
        {
            std::scoped_lock lock(scene_pick_mutex_);
            if (completed_scene_picks_.empty())
            {
                return std::nullopt;
            }
            ScenePickResult result = completed_scene_picks_.front();
            completed_scene_picks_.pop_front();
            return result;
        }

        void RuntimeContext::ProcessScenePickRequests()
        {
            std::deque<spatial::Ray> requests;
            {
                std::scoped_lock lock(scene_pick_mutex_);
                requests.swap(pending_scene_picks_);
            }

            for (const spatial::Ray &ray : requests)
            {
                const std::optional<gameplay::ActorHandle> actor =
                    gameplay_world_ ? gameplay_world_->PickActor(ray) : std::nullopt;
                if (gameplay_world_)
                {
                    gameplay_world_->SetSelectedActor(actor);
                }
                ScenePickResult result{};
                if (actor.has_value())
                {
                    result.hit = true;
                    result.actor = *actor;
                    KP_LOG("LogEditorSelection", LOG_LEVEL_DEBUG,
                           "Selected object: Actor %u:%u", actor->id,
                           static_cast<unsigned int>(actor->generation));
                }
                else
                {
                    KP_LOG("LogEditorSelection", LOG_LEVEL_DEBUG,
                           "Selected object: <none>");
                }

                std::scoped_lock lock(scene_pick_mutex_);
                completed_scene_picks_.push_back(result);
            }
        }

        void RuntimeContext::SetSceneCameraControlCaptured(bool captured)
        {
            scene_camera_control_captured_.store(captured, std::memory_order_release);
            if (input_system_ != nullptr)
            {
                input_system_->SetActiveContextEnabled(captured);
            }
        }

        float RuntimeContext::GetSceneCameraMoveSpeed() const noexcept
        {
            return scene_camera_move_speed_.load(std::memory_order_acquire);
        }

        void RuntimeContext::SetSceneCameraMoveSpeed(float units_per_second)
        {
            if (std::isfinite(units_per_second))
            {
                scene_camera_move_speed_.store(
                    std::clamp(units_per_second, kMinimumSceneCameraMoveSpeed,
                               kMaximumSceneCameraMoveSpeed),
                    std::memory_order_release);
            }
        }

        void RuntimeContext::Clear(ShutdownProgressCallback progress_callback)
        {
            constexpr uint32_t shutdown_units = 7;
            const auto report_progress = [&progress_callback, shutdown_units](
                uint32_t completed_units, const char *label)
            {
                if (!progress_callback)
                {
                    return;
                }
                progress_callback(ShutdownProgress{
                    completed_units, shutdown_units, label != nullptr ? label : ""});
            };

            report_progress(0, "Stopping gameplay");
            scene_camera_control_captured_.store(false, std::memory_order_release);
            scene_camera_move_speed_.store(kDefaultSceneCameraMoveSpeed,
                                           std::memory_order_release);
            {
                std::scoped_lock lock(scene_pick_mutex_);
                pending_scene_picks_.clear();
                completed_scene_picks_.clear();
            }
            // This is called by the render thread while ImGui and the graphics
            // context are still alive. Release GPU objects before the GLFW
            // window/context they depend on.
            // Components enqueue source destruction through RenderSystem. The
            // gameplay World must therefore die before the sink and GPU teardown.
            if (gameplay_editor_bridge_)
            {
                gameplay_editor_bridge_->Shutdown();
                gameplay_editor_bridge_.reset();
            }
            gameplay_command_registrations_ = {};
            report_progress(1, "Releasing level");
            level_instance_.reset();
            // With the level: both are consumers of Asset state, and releasing the copy
            // that describes that state before anything unloads is the safe order.
            asset_catalog_provider_.reset();
            gameplay_world_.reset();
            report_progress(2, "Stopping reflection and scripting");
            if (reflection_system_)
            {
                reflection_system_->Shutdown();
                reflection_system_.reset();
            }
            // Drop sol2 callback closures before their Lua state and the command
            // registry they reference are torn down.
            lua_command_bridge_.reset();
            if (command_registry_)
            {
                command_registry_->Shutdown();
            }
            pending_settings_commands_.clear();
            screenshot_command_registration_ = {};
            glfw_window_capture_command_registration_ = {};
            level_reload_command_registration_ = {};
            render_command_registrations_ = {};
            pipeline_workflow_registrations_ = {};
            render_settings_registrations_.clear();
            render_settings_provider_.reset();
            editor_presentation_settings_registration_ = {};
            editor_presentation_settings_provider_.reset();
            screenshot_service_.reset();
            settings_editor_access_.reset();
            report_progress(3, "Releasing renderer");
            if (render_system_)
            {
                render_system_->Shutdown();
                render_system_.reset();
            }
            settings_registry_.reset();
            project_settings_store_.reset();
            user_settings_store_.reset();
            pending_session_settings_overrides_.clear();
            report_progress(4, "Releasing prepared assets");
            prepared_render_assets_.reset();
            report_progress(5, "Releasing input");
            if (input_system_)
            {
                input_system_->Shutdown();
            }
            report_progress(6, "Closing window");
            if (window_system_)
            {
                window_system_->Cleanup();
                window_system_.reset();
            }
            report_progress(7, "Shutdown complete");
            log_system_.reset();
            lua_vm_.reset();
            memory_sampler_.reset();
        }

        RuntimeContext::~RuntimeContext() = default;

        const reflection::IReflectionCatalog *RuntimeContext::GetReflectionCatalog() const noexcept
        {
            return reflection_system_ != nullptr ? reflection_system_->GetCatalog() : nullptr;
        }

        gameplay::IGameplayEditorSnapshotSource *RuntimeContext::GetGameplayEditorSnapshotSource() noexcept
        {
            return gameplay_editor_bridge_.get();
        }

        gameplay::IGameplayEditorEditSink *RuntimeContext::GetGameplayEditorEditSink() noexcept
        {
            return gameplay_editor_bridge_.get();
        }

        asset::IAssetCatalogSnapshotSource *RuntimeContext::GetAssetCatalogSnapshotSource() noexcept
        {
            // The concrete provider never appears in this signature, so an Editor header
            // including this one still cannot see or name it.
            return asset_catalog_provider_.get();
        }

    }
}
