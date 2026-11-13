#ifndef KPENGINE_RUNTIME_GLOBAL_CONTEXT_H
#define KPENGINE_RUNTIME_GLOBAL_CONTEXT_H

#include <atomic>
#include <array>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>
#include "base/base.h"
#include "command/command_registry.h"
#include "render/render_system.h"
#include "render_asset_preparer.h"
#include "settings/settings_registry.h"
#include "settings/editor_presentation_settings.h"
#include "runtime_camera_control.h"
#include "gameplay/actor/actor_types.h"

namespace kpengine::gameplay
{
    class GameplayWorld;
    class GameplayEditorBridge;
    class IGameplayEditorSnapshotSource;
    class IGameplayEditorEditSink;
}

namespace kpengine::input
{
    class InputSystem;
}

namespace kpengine::script::lua
{
    class LuaVM;
}

namespace kpengine::reflection
{
    class IReflectionCatalog;
    class ReflectionSystem;
}

namespace kpengine::asset
{
    // Only the boundary is visible here. The concrete provider is Runtime's business, and
    // the Editor sees it as this interface alone.
    class IAssetCatalogSnapshotSource;
    class AssetCatalogSnapshotProvider;
}

namespace kpengine::runtime::script
{
    class LuaCommandBridge;
}

namespace kpengine::settings
{
    class SettingsStore;
    class ISettingsEditorAccess;
    class RuntimeSettingsEditorAccess;
}

namespace kpengine::render
{
    class RenderSettingsProvider;
}

namespace kpengine
{
    constexpr float k_unit_scale = 0.01f;
    class WindowSystem;
    class AssetSystem;
    class LevelSystem;
    class LogSystem;
    class WorldSystem;
    class MemoryStatsSampler;


    namespace runtime
    {
        class RuntimeScreenshotService;
        class LevelInstance;

        class RuntimeContext final : public ISceneCameraControlSink,
                                     public ISceneSelectionSink
        {

        public:
            RuntimeContext();
            ~RuntimeContext();
            struct ShutdownProgress
            {
                uint32_t completed_units = 0;
                uint32_t total_units = 0;
                std::string label;
            };
            using ShutdownProgressCallback =
                std::function<void(const ShutdownProgress &)>;
            // Builds the settings catalog and resolves disk/session layers before
            // a host or graphics device consumes startup values.
            void InitializeSettings();
            settings::SettingsResult SetSessionSettingsOverrides(
                settings::SettingsLayerOverrides overrides);
            settings::SettingsLayerOverrides GetSessionSettingsOverrides() const;
            settings::ISettingsEditorAccess *GetSettingsEditorAccess() noexcept;
            settings::EditorPresentationSettingsSnapshot
            GetEditorPresentationSettings() const;
            void PumpSettingsProviders();
            // Creates the traditional scene services. Standalone application
            // hosts deliberately leave this uncalled so they do not construct
            // RenderWorld, GameplayWorld, or the scene window stack.
            void InitializeSceneServices();
            // Creates only the command registry and the commands that need no
            // scene services. A standalone host that owns its own window and
            // backend calls this so it can still serve Runtime commands, without
            // pulling in RenderWorld, GameplayWorld, or the scene window stack;
            // AreSceneServicesInitialized stays false, which is what keeps that
            // boundary checkable.
            void InitializeCommandServices();
            bool AreSceneServicesInitialized() const noexcept
            {
                return render_system_ != nullptr;
            }
            // Installed by Engine so a command can reach the window of the host
            // that is actually presenting -- a standalone host owns its window
            // rather than Runtime's shared one. Resolved per call because a host
            // may create its window on the render thread after Engine::Initialize.
            // When unset, or when the active host owns no window, commands fall
            // back to window_system_.
            void SetHostWindowResolver(std::function<WindowSystem *()> resolver)
            {
                host_window_resolver_ = std::move(resolver);
            }
            // Installed by Engine and called once from InitializeCommandServices,
            // before the agent transport starts, so the host's own providers are
            // registered against a registry that is not yet serving.
            using HostCommandRegistrar =
                std::function<bool(command::CommandRegistry &, std::string &)>;
            void SetHostCommandRegistrar(HostCommandRegistrar registrar)
            {
                host_command_registrar_ = std::move(registrar);
            }
            // Called by Engine after the render startup handshake, on the game thread.
            // This is the Runtime-owned boundary for initial World composition.
            struct StartupResult
            {
                bool success = false;
                std::string diagnostic;
                explicit operator bool() const { return success; }
            };
            void Initialize();
            void InitializePresentation();
            StartupResult PromoteRenderAssets();
            StartupResult FinalizeGameStartup();
            // Runtime-only startup transaction: freeze the CPU render catalog
            // before the render thread creates any GPU state.
            StartupResult PrepareRenderAssets();
            StartupResult PrepareRenderAssets(
                const std::vector<asset::AssetID> &roots,
                const std::optional<render::EnvironmentSourceDesc> &environment = std::nullopt);
            StartupResult QueueRenderAssetsReplacement(
                const std::vector<asset::AssetID> &roots, uint64_t &serial,
                const std::optional<render::EnvironmentSourceDesc> &environment = std::nullopt);
            // Narrow test seam for the game-start controller/possession step.
            // Production leaves this unset and uses GameplayWorld's real
            // controller implementation.
            using StartupControllerSetupOverride =
                std::function<bool(gameplay::GameplayWorld &, input::InputSystem *,
                                   gameplay::ActorHandle)>;
            void SetStartupControllerSetupOverride(StartupControllerSetupOverride override)
            {
                startup_controller_setup_override_ = std::move(override);
            }
            void Clear(ShutdownProgressCallback progress_callback = {});
            void TickGameplay(float delta_time);
            StartupResult InitializeReflection();
            const reflection::IReflectionCatalog *GetReflectionCatalog() const noexcept;
            gameplay::IGameplayEditorSnapshotSource *GetGameplayEditorSnapshotSource() noexcept;
            gameplay::IGameplayEditorEditSink *GetGameplayEditorEditSink() noexcept;

            // The Asset-owned catalog boundary, borrowed by the Editor for its browser.
            // Null when scene services do not exist, which is a state the Editor has to
            // handle rather than assume away. Constructing the provider neither opens the
            // database nor reads anything: only CaptureAssetCatalog() does.
            asset::IAssetCatalogSnapshotSource *GetAssetCatalogSnapshotSource() noexcept;
            void SetStartupLevel(asset::AssetID level_asset) { startup_level_asset_ = level_asset; }
            asset::AssetID GetStartupLevelAsset() const noexcept { return startup_level_asset_; }
            void SetSceneCameraControlCaptured(bool captured) override;
            float GetSceneCameraMoveSpeed() const noexcept override;
            void SetSceneCameraMoveSpeed(float units_per_second) override;
            void EnqueueScenePick(const spatial::Ray &ray) override;
            std::optional<ScenePickResult> ConsumeScenePickResult() override;
            render::IRenderCaptureService *GetRenderCaptureService()
            {
                return render_system_ ? render_system_->GetRenderCaptureService() : nullptr;
            }
            RuntimeScreenshotService *GetScreenshotService() { return screenshot_service_.get(); }
            command::CommandRegistry *GetCommandRegistry() { return command_registry_.get(); }

        public:
            std::unique_ptr<WindowSystem> window_system_;
            std::unique_ptr<render::RenderSystem> render_system_;
            std::unique_ptr<command::CommandRegistry> command_registry_;
            std::shared_ptr<RuntimeScreenshotService> screenshot_service_;
            command::CommandRegistration screenshot_command_registration_;
            command::CommandRegistration glfw_window_capture_command_registration_;
            command::CommandRegistration window_command_registration_;
            command::CommandRegistration level_reload_command_registration_;
            command::CommandRegistration path_trace_probe_command_registration_;
            command::CommandRegistration path_trace_settings_command_registration_;
            command::CommandRegistration screen_space_ao_settings_command_registration_;
            command::CommandRegistration height_fog_settings_command_registration_;
            command::CommandRegistration temporal_aa_settings_command_registration_;
            command::CommandRegistration path_trace_failure_command_registration_;
            std::array<command::CommandRegistration, 3> gameplay_command_registrations_;
            std::unique_ptr<reflection::ReflectionSystem> reflection_system_;
            std::unique_ptr<gameplay::GameplayWorld> gameplay_world_;
            std::unique_ptr<gameplay::GameplayEditorBridge> gameplay_editor_bridge_;
            // Owns the committed startup level. Its destructor must unload
            // level-created Actors before GameplayWorld and RenderSystem.
            std::unique_ptr<LevelInstance> level_instance_;
            // Borrows the process-lifetime AssetManager, so it can be released at any
            // point in Clear without racing Asset teardown; it is released with the level,
            // before anything that could unload what a capture described.
            std::unique_ptr<asset::AssetCatalogSnapshotProvider> asset_catalog_provider_;
            std::unique_ptr<LogSystem> log_system_;
            std::unique_ptr<input::InputSystem> input_system_;

            // Platform seam for OS-level measurement (memory stats). Chosen by PlatformType
            // like the window system; the editor reads it through EditorContext, never the OS.
            std::unique_ptr<MemoryStatsSampler> memory_sampler_;

            // Script hosting. LuaVM is engine-agnostic (script/lua/lua_vm.h); the
            // future ScriptSystem binding layer will sit above it (docs/status.md item 7).
            std::unique_ptr<::kpengine::script::lua::LuaVM> lua_vm_;
            std::unique_ptr<::kpengine::runtime::script::LuaCommandBridge> lua_command_bridge_;

            std::thread::id game_thread_id_;
            std::thread::id render_thread_id_;

            GraphicsAPIType graphics_api_type_;
            bool vsync_ = true;
            asset::AssetID startup_level_asset_;

            std::shared_ptr<const render::PreparedRenderAssetCatalog> prepared_render_assets_;

        private:
            void EnsureSceneServices();
            void ProcessScenePickRequests();
            StartupResult ReloadStartupLevel();
            command::CommandResult SubmitRenderSettingsCommandEdit(
                std::string_view section_key,
                settings::SettingValues changed_values,
                const command::CommandContext &context,
                std::optional<render::PathTraceOutputProbe> output_probe = std::nullopt);

            struct PendingSettingsCommand
            {
                std::function<void(command::CommandResult)> complete;
                std::optional<render::PathTraceOutputProbe> output_probe;
                uint64_t command_request_id = 0;
            };

            std::atomic<bool> scene_camera_control_captured_{false};
            std::atomic<float> scene_camera_move_speed_{kDefaultSceneCameraMoveSpeed};
            std::mutex scene_pick_mutex_;
            std::deque<spatial::Ray> pending_scene_picks_;
            std::deque<ScenePickResult> completed_scene_picks_;
            StartupControllerSetupOverride startup_controller_setup_override_;
            std::function<WindowSystem *()> host_window_resolver_;
            HostCommandRegistrar host_command_registrar_;
            std::unique_ptr<settings::SettingsRegistry> settings_registry_;
            std::unique_ptr<settings::SettingsStore> project_settings_store_;
            std::unique_ptr<settings::SettingsStore> user_settings_store_;
            std::unique_ptr<settings::RuntimeSettingsEditorAccess> settings_editor_access_;
            std::unique_ptr<settings::EditorPresentationSettingsProvider>
                editor_presentation_settings_provider_;
            settings::SettingsProviderRegistration editor_presentation_settings_registration_;
            std::unique_ptr<render::RenderSettingsProvider> render_settings_provider_;
            std::vector<settings::SettingsProviderRegistration>
                render_settings_registrations_;
            std::map<uint64_t, PendingSettingsCommand> pending_settings_commands_;
            settings::SettingsLayerOverrides pending_session_settings_overrides_;

        };

        extern RuntimeContext global_runtime_context;
    }
}

#endif
