#include "editor/editor.h"

#include <cassert>
#include <algorithm>
#include <array>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>

#include "editor/ui/editor_ui_session_commands.h"
#include "editor/ui/editor_ui.h"
#include "config/path.h"
#include "editor/log/editor_log_component.h"
#include "editor/settings/editor_settings.h"
#include "editor/settings/editor_layout_settings.h"
#include "editor/context/editor_context.h"
#include "runtime/settings/editor/settings_editor.h"
#include "runtime/engine.h"
#include "runtime/runtime_global_context.h"
#include "runtime/window/window_system.h"
#include "log/logger.h"

namespace kpengine::editor
{
    namespace
    {
        constexpr std::string_view kLogPanelId = "log";
        constexpr std::array<const char *, 4> kColorChannels{
            "red", "green", "blue", "alpha"};
        constexpr std::array<const char *, 5> kLogLevels{
            "debug", "info", "warning", "error", "fatal"};

        settings::SettingValues ToSettingValues(const EditorSettings &legacy)
        {
            settings::SettingValues values;
            const std::array<float, 4> background{
                legacy.background_color.r, legacy.background_color.g,
                legacy.background_color.b, legacy.background_color.a};
            for (std::size_t channel = 0; channel < kColorChannels.size(); ++channel)
            {
                values.emplace("background_" + std::string{kColorChannels[channel]},
                    reflection::ReflectionValue{static_cast<double>(background[channel])});
            }
            for (std::size_t level = 0; level < kLogLevels.size(); ++level)
            {
                const EditorLogColor &color = legacy.log_colors[level];
                const std::array<float, 4> channels{color.r, color.g, color.b, color.a};
                for (std::size_t channel = 0; channel < kColorChannels.size(); ++channel)
                {
                    values.emplace("log_" + std::string{kLogLevels[level]} + "_" +
                                   kColorChannels[channel],
                        reflection::ReflectionValue{static_cast<double>(channels[channel])});
                }
            }
            return values;
        }

        bool CanImportLegacyAppearance(const settings::SettingsResolvedSnapshot &resolved)
        {
            const auto section = std::find_if(resolved.sections.begin(), resolved.sections.end(),
                [](const settings::ResolvedSettingsSection &candidate)
                {
                    return candidate.key == settings::kEditorAppearanceSection;
                });
            if (section == resolved.sections.end() || section->properties.empty())
                return false;
            return std::all_of(section->properties.begin(), section->properties.end(),
                [](const auto &entry)
                {
                    return entry.second.source == settings::SettingValueSource::CompiledDefault;
                });
        }

        void ImportLegacyAppearanceSettings()
        {
            settings::ISettingsEditorAccess *const access =
                runtime::global_runtime_context.GetSettingsEditorAccess();
            if (access == nullptr ||
                !CanImportLegacyAppearance(access->CaptureSnapshot().resolved))
                return;
            try
            {
                const std::string legacy_path = GetSettingsPath();
                if (!std::filesystem::exists(legacy_path))
                    return;
                const EditorSettings legacy = ReadEditorSettings(legacy_path);
                settings::SettingsLayerOverrides overrides =
                    runtime::global_runtime_context.GetSessionSettingsOverrides();
                overrides[settings::kEditorAppearanceSection] = ToSettingValues(legacy);
                const settings::SettingsResult result =
                    runtime::global_runtime_context.SetSessionSettingsOverrides(std::move(overrides));
                if (!result)
                    KP_LOG("LogEditor", LOG_LEVEL_WARNING,
                           "legacy editor appearance import failed: %s",
                           result.diagnostic.c_str());
            }
            catch (const std::exception &error)
            {
                KP_LOG("LogEditor", LOG_LEVEL_WARNING,
                       "legacy editor appearance unavailable (%s)", error.what());
            }
        }

        class SettingsPanel final : public EditorPanelContent
        {
        public:
            explicit SettingsPanel(settings::ISettingsEditorAccess *access)
                : editor_(access)
            {
            }

            void Update(const bool visible) override { editor_.Update(visible); }
            void DrawContent(ui::UiContext &context) override
            {
                editor_.RenderContent(context);
            }
            EditorPanelCloseDecision OnCloseRequested() override
            {
                return Convert(editor_.RequestClose());
            }
            EditorPanelCloseDecision PollCloseRequest() override
            {
                return Convert(editor_.PollCloseRequest());
            }

        private:
            static EditorPanelCloseDecision Convert(
                const SettingsEditorCloseDecision decision)
            {
                switch (decision)
                {
                case SettingsEditorCloseDecision::Accept:
                    return EditorPanelCloseDecision::Accept;
                case SettingsEditorCloseDecision::Defer:
                    return EditorPanelCloseDecision::Defer;
                case SettingsEditorCloseDecision::Cancel:
                    return EditorPanelCloseDecision::Cancel;
                case SettingsEditorCloseDecision::NoDecision:
                default:
                    return EditorPanelCloseDecision::NoDecision;
                }
            }

            SettingsEditor editor_;
        };
    }

    Editor::Editor() : editor_ui_(std::make_shared<EditorUI>())
    {
    }

    Editor::~Editor() = default;

    void Editor::Initialize(kpengine::runtime::Engine *engine)
    {
        assert(engine);
        engine_ = engine;

        // Editor systems reach the runtime through the editor context, mirroring the
        // runtime's own global context. Runs on the main thread; nothing here touches
        // the GPU — the UI is built later on the render thread (InitEditorUI).
        runtime::RuntimeContext &runtime_ctx = runtime::global_runtime_context;
        ImportLegacyAppearanceSettings();
        EditorContextInitInfo init_info{};
        init_info.window_system = runtime_ctx.window_system_.get();
        init_info.render_system = runtime_ctx.render_system_.get();
        init_info.log_system = runtime_ctx.log_system_.get();
        init_info.input_system = runtime_ctx.input_system_.get();
        init_info.runtime_engine = engine;
        init_info.memory_sampler = runtime_ctx.memory_sampler_.get();
        init_info.graphics_api_type = runtime_ctx.graphics_api_type_;

        global_editor_context.editor = this;
        global_editor_context.Initialize(init_info);

        initialized_ = true;
        KP_LOG("LogEditor", LOG_LEVEL_INFO, "Editor initializing...");
    }

    void Editor::InitEditorUI()
    {
        assert(initialized_);
        assert(global_editor_context.window_system_);

        // Runs on the render thread — ImGui + GL/Vulkan context affinity requires it.
        EditorUIInitInfo init_info{};
        init_info.window = global_editor_context.window_system_->GetNativeHandle();
        const settings::EditorPresentationSettingsSnapshot appearance =
            runtime::global_runtime_context.GetEditorPresentationSettings();
        init_info.background_color_override = ui::UiColor{
            appearance.background_color[0], appearance.background_color[1],
            appearance.background_color[2], appearance.background_color[3]};
        presentation_settings_revision_ = appearance.revision;
        init_info.editor_presentation_bridge =
            global_editor_context.render_system_->GetEditorPresentationBridge();
        init_info.engine = engine_;
        init_info.memory_sampler = global_editor_context.memory_sampler_;
        init_info.render_system = global_editor_context.render_system_;
        init_info.command_registry = runtime::global_runtime_context.GetCommandRegistry();
        init_info.snapshot_store = &ui_snapshot_store_;
        init_info.input_system = global_editor_context.input_system_;
        init_info.window_system = global_editor_context.window_system_;
        init_info.camera_control_sink = &runtime::global_runtime_context;
        init_info.scene_selection_sink = &runtime::global_runtime_context;
        init_info.reflection_catalog = runtime::global_runtime_context.GetReflectionCatalog();
        init_info.actor_snapshot_source =
            runtime::global_runtime_context.GetGameplayEditorSnapshotSource();
        init_info.actor_edit_sink = runtime::global_runtime_context.GetGameplayEditorEditSink();
        init_info.startup_snapshot_source = [engine = engine_]
        {
            return engine != nullptr ? engine->GetStartupSnapshot()
                                     : runtime::StartupSnapshot{};
        };
        editor_ui_->InitializePresentation(init_info);
        RegisterUiSessionCommands();
    }

    void Editor::RegisterUiSessionCommands()
    {
        runtime::command::CommandRegistry *const registry =
            runtime::global_runtime_context.GetCommandRegistry();
        if (registry == nullptr || ui_session_registration_) return;
        std::string diagnostic;
        ui_session_registration_ = RegisterEditorUiSession(*registry, ui_snapshot_store_,
            editor_ui_ != nullptr ? editor_ui_->SessionId() : 0,
            "editor", engine_ != nullptr ? engine_->GetApplicationMode() : "scene3d", diagnostic);
        if (!ui_session_registration_)
            KP_LOG("LogEditor", LOG_LEVEL_WARNING, "UI session registration failed: %s",
                   diagnostic.c_str());
    }

    void Editor::PromoteEditorWorkspace()
    {
        if (initialized_)
        {
            // Reflection and the Gameplay editor bridge are initialized by the
            // game thread after render presentation starts. Refresh these
            // borrowed services at the startup commit barrier, immediately
            // before the render thread builds the workspace tools.
            editor_ui_->SetActorInspectionServices(
                runtime::global_runtime_context.GetReflectionCatalog(),
                runtime::global_runtime_context.GetGameplayEditorSnapshotSource(),
                runtime::global_runtime_context.GetGameplayEditorEditSink());
            // Borrowed for the lifetime of the built workspace and never owned here: the
            // provider is Runtime's, and the Editor only reads snapshots through it.
            editor_ui_->SetAssetCatalogSnapshotSource(
                runtime::global_runtime_context.GetAssetCatalogSnapshotSource());
            editor_ui_->SetActiveLevelAsset(
                runtime::global_runtime_context.GetStartupLevelAsset());

            const settings::EditorPresentationSettingsSnapshot appearance =
                runtime::global_runtime_context.GetEditorPresentationSettings();
            LogLevelColorTable log_colors{};
            for (std::size_t level = 0; level < log_colors.size(); ++level)
            {
                log_colors[level] = {appearance.log_colors[level][0],
                    appearance.log_colors[level][1], appearance.log_colors[level][2],
                    appearance.log_colors[level][3]};
            }
            auto log_panel = std::make_unique<EditorLogComponent>(
                global_editor_context.log_system_, log_colors);
            log_component_ = log_panel.get();
            editor_ui_->AddWorkspacePanel(std::string{kLogPanelId}, "Log",
                std::move(log_panel),
                true, std::string{"tool_row"});
            editor_ui_->AddWorkspacePanel(std::string{kEditorSettingsPanelId}, "Settings",
                std::make_unique<SettingsPanel>(
                    runtime::global_runtime_context.GetSettingsEditorAccess()),
                false, std::nullopt);
            editor_ui_->PromoteToWorkspace();
            presentation_settings_revision_ = appearance.revision;
        }
    }

    void Editor::ActivateWorkspace()
    {
        // Kept as an explicit game-thread seam so workspace activation is ordered
        // after level instantiation and before the render-thread UI promotion.
    }

    void Editor::TickPresentation()
    {
        if (initialized_)
        {
            const settings::EditorPresentationSettingsSnapshot appearance =
                runtime::global_runtime_context.GetEditorPresentationSettings();
            if (appearance.revision != presentation_settings_revision_)
            {
                if (editor_ui_ != nullptr)
                {
                    editor_ui_->SetBackgroundColor({appearance.background_color[0],
                        appearance.background_color[1], appearance.background_color[2],
                        appearance.background_color[3]});
                }
                if (log_component_ != nullptr)
                {
                    LogLevelColorTable colors{};
                    for (std::size_t level = 0; level < colors.size(); ++level)
                    {
                        colors[level] = {appearance.log_colors[level][0],
                            appearance.log_colors[level][1], appearance.log_colors[level][2],
                            appearance.log_colors[level][3]};
                    }
                    log_component_->SetColors(colors);
                }
                presentation_settings_revision_ = appearance.revision;
            }
            editor_ui_->Render();
        }
    }

    void Editor::Tick()
    {
        TickPresentation();
    }

    void Editor::BeginClosing()
    {
        if (initialized_ && editor_ui_)
        {
            editor_ui_->BeginClosing();
        }
    }

    void Editor::Clear()
    {
        // Called on the main thread after the render thread joined; the ImGui state
        // was already torn down there (CloseUI), this only resets editor state.
        global_editor_context.Clear();
        log_component_ = nullptr;
        presentation_settings_revision_ = 0;
        ui_session_registration_ = {};
        if (editor_ui_ != nullptr) ui_snapshot_store_.Clear(editor_ui_->SessionId());
        editor_ui_.reset();
        initialized_ = false;
    }

    void Editor::CloseUI()
    {
        log_component_ = nullptr;
        ui_session_registration_ = {};
        if (editor_ui_ != nullptr) ui_snapshot_store_.Clear(editor_ui_->SessionId());
        if (editor_ui_)
        {
            editor_ui_->Close();
        }
    }

}
