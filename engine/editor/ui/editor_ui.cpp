#include "editor/ui/editor_ui.h"

#include "editor/platform/editor_imgui_renderer.h"
#include <algorithm>
#include <chrono>
#include <array>
#include <cmath>
#include <glfw/glfw3.h>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <vector>
#include <nlohmann/json.hpp>
#include "config/path.h"
#include "editor/ui/component/editor_panel_content.h"
#include "editor/ui/component/editor_camera_settings_component.h"
#include "editor/ui/component/editor_startup_profiler_component.h"
#include "editor/startup/startup_loading_view.h"
#include "editor/ui/component/editor_console_component.h"
#include "editor/scene/scene_editor_diagnostics.h"
#include "editor/asset/editor_asset_browser_component.h"
#include "editor/asset/editor_asset_reference_component.h"
#include "editor/ui/component/editor_menubar_component.h"
#include "editor/ui/component/editor_viewport_component.h"
#include "editor/settings/editor_layout_settings.h"
#include "editor/workspace/editor_workspace_settings.h"
#include "editor/profile/editor_builtin_metrics.h"
#include "editor/profile/editor_profile_bar.h"
#include "editor/profile/editor_profile_metrics.h"
#include "runtime/gameplay/editor/actor_editor_model.h"
#include "editor/actor/editor_world_outliner_component.h"
#include "editor/actor/editor_actor_inspector_component.h"
#include "platform/memory_stats_sampler.h"
#include "runtime/engine.h"
#include "runtime/render/render_system.h"
#include "asset/shader.h"
#include "asset/shader_program.h"
#include "render/prepared_render_asset_catalog.h"
#include "runtime/runtime_camera_control.h"
#include "runtime/input/input_system.h"
#include "window/window_system.h"
#include "runtime/screenshot/runtime_screenshot_service.h"
#include "log/logger.h"

namespace kpengine::editor
{
    struct EditorWorkspacePanelContribution
    {
        std::string id;
        std::string title;
        std::unique_ptr<EditorPanelContent> panel;
        bool open = true;
        std::optional<std::string> region = std::string{"tool_row"};
    };

    namespace
    {
        constexpr std::size_t kMaximumQueuedPanelCommands = 64u;

        std::string PanelLocation(const WorkspacePanelState &panel)
        {
            return panel.region.value_or("float");
        }

        bool IsActivePanel(const EditorWorkspaceModel &model,
                           const WorkspacePanelState &panel)
        {
            return panel.open && (!panel.region || model.ActivePanel(*panel.region) == panel.id);
        }

        std::string FormatPanelState(const EditorWorkspaceModel &model,
                                     const WorkspacePanelState &panel)
        {
            std::ostringstream output;
            output << "id=" << panel.id << " title=\"" << panel.title << "\""
                   << " open=" << (panel.open ? "true" : "false")
                   << " location=" << PanelLocation(panel)
                   << " active=" << (IsActivePanel(model, panel) ? "true" : "false")
                   << " locked=" << (model.IsLocked(panel.id) ? "true" : "false");
            return output.str();
        }

        runtime::command::CommandResult PanelResult(
            const EditorWorkspaceModel &model, const WorkspacePanelState &panel,
            std::string message,
            std::uint64_t request_id)
        {
            return {runtime::command::CommandStatus::Success,
                    std::move(message),
                    request_id,
                    {{"id", panel.id},
                     {"title", panel.title},
                     {"open", panel.open},
                     {"active", IsActivePanel(model, panel)},
                     {"floating", !panel.region.has_value()},
                     {"locked", model.IsLocked(panel.id)},
                     {"location", PanelLocation(panel)}}};
        }

        WorkspaceLayoutState FromLegacyLayout(
            const EditorLayoutState &legacy, const EditorWorkspaceModel &model)
        {
            WorkspaceLayoutState state = model.CaptureLayoutState();
            for (std::size_t index = 0; index < kEditorSplitterCount; ++index)
            {
                const auto id = static_cast<EditorSplitterId>(index);
                const char *const key = EditorLayoutModel::SplitterKey(id);
                if (key == nullptr || key[0] == '\0' || legacy.fractions[index] < 0.0f)
                    continue;
                const auto split = std::find_if(state.split_fractions.begin(),
                    state.split_fractions.end(), [key](const auto &candidate)
                    { return candidate.first == key; });
                if (split != state.split_fractions.end()) split->second = legacy.fractions[index];
            }

            for (const EditorPlacementRecord &record : legacy.placements)
            {
                const auto panel = std::find_if(state.panels.begin(), state.panels.end(),
                    [&record](const WorkspacePanelLayoutState &candidate)
                    { return candidate.id == record.panel_id; });
                if (panel == state.panels.end()) continue;
                if (!record.dock_key.empty() &&
                    EditorLayoutModel::RegionFromKey(record.dock_key) == EditorLayoutSlot::Count)
                    continue;
                panel->region = record.dock_key.empty()
                    ? std::nullopt : std::optional<std::string>{record.dock_key};
                if (record.open) panel->open = *record.open;
                panel->locked = record.locked;
            }

            for (auto &[region, locked] : state.locked_regions)
            {
                const auto record = std::find_if(legacy.placements.begin(),
                    legacy.placements.end(), [&region](const EditorPlacementRecord &candidate)
                    { return candidate.dock_key == region; });
                locked = record != legacy.placements.end() && record->locked;
            }
            return state;
        }

    }

    EditorUI::EditorUI() : asset_reference_model_(asset_browser_model_)
    {
    }

    void EditorUI::Initialize(const EditorUIInitInfo &init_info)
    {
        InitializePresentation(init_info);
        try
        {
            PromoteToWorkspace();
        }
        catch (...)
        {
            Close();
            throw;
        }
    }

    void EditorUI::InitializePresentation(const EditorUIInitInfo &init_info)
    {
        if (presentation_host_.IsInitialized() || !components_.empty())
        {
            Close();
        }
        try
        {
            init_info_ = init_info;
            presentation_host_.Initialize({
                .window = init_info.window,
                .presentation_bridge = init_info.editor_presentation_bridge,
                .renderer_factory = init_info.renderer_factory,
                .wsi_factory = init_info.wsi_factory,
                .background_color = init_info.background_color_override});
            if (init_info.snapshot_store != nullptr)
                presentation_host_.SetSnapshotSource(*init_info.snapshot_store, "editor",
                    init_info.engine != nullptr ? init_info.engine->GetApplicationMode() : "editor", {});

            BuildLoadingTree();

        }
        catch (const std::exception &e)
        {
            Close();
            KP_LOG("LogEditorUI", LOG_LEVEL_WARNING,
                   "editor UI initialization rolled back (%s)", e.what());
            throw;
        }
        catch (...)
        {
            Close();
            throw;
        }
    }

    void EditorUI::BuildMenuBar(render::RenderSystem *render_system)
    {
        // Render-capture is the first bound action: RenderSystem owns the capture
        // service wired to the scene target, so the editor reuses the runtime
        // screenshot export path without touching Render or Graphics internals.
        if (render_system && render_system->GetRenderCaptureService())
        {
            screenshot_service_ = std::make_unique<runtime::RuntimeScreenshotService>(
                *render_system->GetRenderCaptureService());
        }

        // Top-level menu bar first so it draws above the tool windows.
        std::vector<Menu> menus;
        menus.push_back(Menu{"File"});
        menus.push_back(Menu{"Edit"});

        Menu settings_menu{"Settings"};
        settings_menu.id = "settings";
        settings_menu.items.push_back(MenuItem{
            "Editor Settings",
            {},
            true,
            [this] { if (workspace_) workspace_->ShowPanel(kEditorSettingsPanelId); },
            [this]
            {
                const WorkspacePanelState *const panel = workspace_
                    ? workspace_->Model().FindPanel(kEditorSettingsPanelId) : nullptr;
                return panel != nullptr && panel->open;
            },
            "editor_settings",
        });
        settings_menu.items.push_back(MenuItem{
            "Workspace Layout",
            {},
            workspace_ != nullptr,
            [this] { if (workspace_) workspace_->ToggleSettings(); },
            [this] { return workspace_ != nullptr && workspace_->SettingsOpen(); },
            "workspace_layout",
        });
        menus.push_back(std::move(settings_menu));

        // One item per registered workspace panel, built from the model rather than written
        // out by hand. Hardcoding panel ids is exactly how this menu drifted:
        // the Debug Viewer and Performance Profiler became tabs with no View entry, and a
        // CLOSED one then had nothing that could reopen it — the terminal-state bug ED1
        // and ED2 each hit. Iterating registered panels cannot drift. This builder runs
        // after workspace registration so it reflects the current panel set.
        //
        // View actions toggle visibility at the panel's persisted workspace location.
        Menu view_menu{"View"};
        view_menu.id = "view";
        MenuItem fullscreen{"Fullscreen Viewport", "F11", init_info_.window_system != nullptr,
            [this] { init_info_.window_system->QueueFullscreenRequest(true); }};
        fullscreen.id = "fullscreen_viewport";
        view_menu.items.push_back(std::move(fullscreen));
        if (workspace_ != nullptr)
        {
            for (const WorkspacePanelState &panel : workspace_->Model().Panels())
            {
            // The id is captured by value: it must not borrow from an entry, so that a
            // later model edit cannot leave the menu holding a dangling reference.
            const std::string id = panel.id;
            MenuItem view_item{
                panel.title,
                {},
                true,
                [this, id]
                {
                    if (workspace_ == nullptr) return;
                    WorkspacePanelState *const target = workspace_->Model().FindPanel(id);
                    if (target != nullptr && target->open)
                        workspace_->ClosePanel(id);
                    else
                        workspace_->ShowPanel(id);
                },
                [this, id]
                {
                    const WorkspacePanelState *const target = workspace_
                        ? workspace_->Model().FindPanel(id) : nullptr;
                    return target != nullptr && target->open;
                },
            };
            view_item.id = id;
            view_menu.items.push_back(std::move(view_item));
            }
        }
        menus.push_back(std::move(view_menu));

        Menu tool_menu{"Tool"};
        tool_menu.id = "tool";
        tool_menu.items.push_back(MenuItem{
            "Capture Screenshot",
            {},
            screenshot_service_ != nullptr,
            [this] { TriggerScreenshot(); },
            {},
            "capture_screenshot",
        });
        tool_menu.items.push_back(MenuItem{
            "UI Glow",
            {},
            true,
            [this] { glow_enabled_ = !glow_enabled_; },
            [this] { return glow_enabled_; },
            "ui_glow",
        });
        menus.push_back(std::move(tool_menu));
        menus.push_back(Menu{"Help"});
        components_.push_back(std::make_unique<EditorMainMenuBarComponent>(menus));
    }

    void EditorUI::TriggerScreenshot()
    {
        if (!screenshot_service_)
        {
            return;
        }
        // Empty output path selects a UTC name below save/screenshots/; the
        // export service owns naming, directory creation, and file I/O. The
        // completion callback lands on the render thread when the readback
        // resolves, so it only logs — it never touches ImGui state.
        screenshot_service_->RequestScreenshot(
            {}, [](runtime::ScreenshotResult result)
            {
                if (result.IsSuccess())
                {
                    KP_LOG("LogEditorUI", LOG_LEVEL_INFO, "Screenshot saved: %s",
                           result.output_path.c_str());
                }
                else
                {
                    KP_LOG("LogEditorUI", LOG_LEVEL_WARNING, "Screenshot failed: %s",
                           result.diagnostic.c_str());
                }
        });
    }

    void EditorUI::OpenAssetReferenceViewer()
    {
        if (asset_reference_model_.RootKey().empty())
        {
            // Resolve the runtime-owned level through the captured snapshot. A live asset
            // can be merged into an archive product, so constructing a runtime key directly
            // would miss the canonical product node and lose its dependency edges.
            const asset::AssetCatalogSnapshot *const snapshot = asset_browser_model_.Snapshot();
            if (active_level_asset_pack_.has_value() && snapshot != nullptr)
            {
                for (const asset::AssetCatalogNode &node : snapshot->nodes)
                {
                    if (node.packed_runtime_asset_id.has_value() &&
                        *node.packed_runtime_asset_id == *active_level_asset_pack_ &&
                        node.type == asset::AssetType::KPAT_Level)
                    {
                        asset_reference_model_.SetRoot(node.stable_key);
                        break;
                    }
                }
            }

            // Keep an explicit browser selection useful in test/editor states where no
            // active level has been published. Do not silently select an unrelated material.
            if (asset_reference_model_.RootKey().empty())
            {
                if (const AssetBrowserRow *const selected = asset_browser_model_.SelectedRow();
                    selected != nullptr)
                {
                    asset_reference_model_.SetRoot(selected->stable_key);
                }
            }
        }
        if (workspace_ != nullptr)
            workspace_->ShowPanel(kEditorAssetReferenceViewerId);
    }

    void EditorUI::RegisterPanelCommands()
    {
        if (init_info_.command_registry == nullptr || !panel_command_registrations_.empty())
        {
            return;
        }

        EditorPanelCommandRegistrationResult registration = RegisterEditorPanelCommands(
            *init_info_.command_registry,
            [this](EditorPanelCommandRequest request)
            {
                return EnqueuePanelCommand(std::move(request));
            });
        if (!registration.succeeded)
        {
            KP_LOG("LogEditorUI", LOG_LEVEL_WARNING,
                   "editor panel commands unavailable: %s", registration.diagnostic.c_str());
            return;
        }
        panel_command_registrations_ = std::move(registration.registrations);
    }

    void EditorUI::RegisterWorkspaceCommands()
    {
        if (init_info_.command_registry == nullptr ||
            !workspace_command_registrations_.empty())
            return;

        auto registration = RegisterEditorWorkspaceCommands(
            *init_info_.command_registry,
            [this](EditorWorkspaceCommandRequest request)
            {
                return EnqueueWorkspaceCommand(std::move(request));
            });
        if (!registration.succeeded)
        {
            KP_LOG("LogEditorUI", LOG_LEVEL_WARNING,
                   "editor workspace commands unavailable: %s",
                   registration.diagnostic.c_str());
            return;
        }
        workspace_command_registrations_ = std::move(registration.registrations);
    }

    bool EditorUI::EnqueueWorkspaceCommand(EditorWorkspaceCommandRequest request)
    {
        if (!request.completion)
            return false;
        std::scoped_lock lock(workspace_command_mutex_);
        if (workspace_command_requests_.size() >= kMaximumQueuedPanelCommands)
            return false;
        workspace_command_requests_.push_back(std::move(request));
        return true;
    }

    void EditorUI::DrainWorkspaceCommands()
    {
        std::deque<EditorWorkspaceCommandRequest> requests;
        {
            std::scoped_lock lock(workspace_command_mutex_);
            requests.swap(workspace_command_requests_);
        }

        using Json = nlohmann::json;
        using runtime::command::CommandResult;
        using runtime::command::CommandStatus;
        auto *const window = init_info_.window_system;
        const bool fullscreen = window && window->IsFullscreen();
        if (pending_fullscreen_)
        {
            auto request = std::move(*pending_fullscreen_);
            pending_fullscreen_.reset();
            const bool applied = fullscreen == request.fullscreen;
            request.completion({applied ? CommandStatus::Success : CommandStatus::Failed,
                applied ? "Viewport mode applied" : "Window could not switch display mode",
                0, {{"fullscreen", fullscreen}}});
        }
        for (EditorWorkspaceCommandRequest &request : requests)
        {
            CommandResult result;
            if (!workspace_promoted_ || workspace_ == nullptr)
            {
                result = {CommandStatus::Failed, "Editor workspace is not available", 0, {}};
            }
            else if (request.kind == EditorWorkspaceCommandKind::SetFullscreen)
            {
                if (!window || !init_info_.render_system)
                    result = {CommandStatus::Failed, "Scene viewport unavailable", 0, {}};
                else if (pending_fullscreen_)
                    result = {CommandStatus::Failed, "Viewport mode change pending", 0, {}};
                else if (fullscreen == request.fullscreen)
                    result = {CommandStatus::Success, "Viewport mode already active", 0,
                              {{"fullscreen", fullscreen}}};
                else
                {
                    window->QueueFullscreenRequest(request.fullscreen);
                    pending_fullscreen_ = std::move(request);
                    continue;
                }
            }
            else if (request.kind == EditorWorkspaceCommandKind::Query)
            {
                Json splits = Json::object();
                for (const WorkspaceSplit &split : workspace_->Model().Preset().splits)
                    splits[split.id] = split.fraction;

                Json panels = Json::array();
                for (const WorkspacePanelState &panel : workspace_->Model().Panels())
                {
                    panels.push_back({{"id", panel.id}, {"title", panel.title},
                        {"open", panel.open}, {"location", PanelLocation(panel)},
                        {"active", IsActivePanel(workspace_->Model(), panel)},
                        {"locked", workspace_->Model().IsLocked(panel.id)}});
                }
                Json workspace{{"layout_file", GetEditorLayoutPath()},
                               {"fullscreen", fullscreen},
                               {"splits", std::move(splits)},
                               {"panels", std::move(panels)}};
                result = {CommandStatus::Success, "Current editor workspace", 0,
                    {{"panel_count", static_cast<std::uint64_t>(
                        workspace_->Model().Panels().size())}}};
                result.structured_json.emplace("workspace", workspace.dump());
            }
            else if (request.kind == EditorWorkspaceCommandKind::OpenSettings)
            {
                workspace_->OpenSettings();
                result = {CommandStatus::Success, "Workspace Settings opened", 0, {}};
            }
            else if (request.kind == EditorWorkspaceCommandKind::SetSplit)
            {
                const auto split = std::find_if(workspace_->Model().Preset().splits.begin(),
                    workspace_->Model().Preset().splits.end(), [&request](const WorkspaceSplit &item)
                    { return item.id == request.id; });
                if (split == workspace_->Model().Preset().splits.end() ||
                    !std::isfinite(request.fraction))
                {
                    result = {CommandStatus::InvalidArguments,
                        "Unknown or non-draggable workspace split: " + request.id, 0, {}};
                }
                else
                {
                    (void)workspace_->Model().SetSplitFraction(request.id,
                        static_cast<float>(request.fraction));
                    layout_save_pending_ = true;
                    result = SaveLayoutState()
                        ? CommandResult{CommandStatus::Success, "Workspace split saved", 0,
                              {{"fraction", split->fraction}}}
                        : CommandResult{CommandStatus::Failed,
                              "Split changed but workspace persistence failed", 0, {}};
                }
            }
            else if (request.kind == EditorWorkspaceCommandKind::SetPanel)
            {
                WorkspacePanelState *const panel = workspace_->Model().FindPanel(request.id);
                if (panel == nullptr)
                {
                    result = {CommandStatus::NotFound, "Unknown workspace panel: " + request.id,
                              0, {}};
                }
                else
                {
                    if (request.open)
                        workspace_->ShowPanel(request.id);
                    else
                        workspace_->ClosePanel(request.id);
                    layout_save_pending_ = true;
                    result = SaveLayoutState()
                        ? CommandResult{CommandStatus::Success, "Workspace panel updated", 0,
                              {{"open", request.open}}}
                        : CommandResult{CommandStatus::Failed,
                              "Panel changed but workspace persistence failed", 0, {}};
                }
            }
            else if (request.kind == EditorWorkspaceCommandKind::SetLock)
            {
                EditorWorkspaceModel &model = workspace_->Model();
                const auto region = std::find_if(model.Preset().regions.begin(),
                    model.Preset().regions.end(), [&request](const WorkspaceRegion &candidate)
                    { return candidate.id == request.id; });
                bool changed = false;
                if (region != model.Preset().regions.end())
                {
                    changed = model.SetRegionLocked(request.id, request.locked);
                }
                else
                {
                    WorkspacePanelState *const panel = model.FindPanel(request.id);
                    if (panel == nullptr)
                    {
                        result = {CommandStatus::NotFound,
                            "Unknown workspace dock or panel: " + request.id, 0, {}};
                    }
                    else if (panel->region)
                    {
                        result = {CommandStatus::InvalidArguments,
                            "Pass the dock region ID to change a docked panel's lock", 0, {}};
                    }
                    else
                    {
                        changed = model.SetPanelLocked(request.id, request.locked);
                    }
                }
                if (region != model.Preset().regions.end() || changed)
                {
                    layout_save_pending_ = true;
                    result = SaveLayoutState()
                        ? CommandResult{CommandStatus::Success, "Workspace lock updated", 0,
                              {{"id", request.id}, {"locked", request.locked}}}
                        : CommandResult{CommandStatus::Failed,
                              "Lock changed but workspace persistence failed", 0, {}};
                }
            }
            else if (request.kind == EditorWorkspaceCommandKind::MovePanel)
            {
                WorkspacePanelState *const panel = workspace_->Model().FindPanel(request.id);
                bool moved = false;
                if (panel == nullptr)
                {
                    result = {CommandStatus::NotFound, "Unknown workspace panel: " + request.id,
                              0, {}};
                }
                else if (request.location == "float")
                {
                    moved = workspace_->Model().Float(request.id);
                    if (moved) workspace_->ShowPanel(request.id);
                }
                else
                {
                    moved = workspace_->Model().MoveToRegion(request.id, request.location);
                }
                if (panel != nullptr)
                {
                    if (!moved)
                    {
                        result = {CommandStatus::Failed,
                            "Panel could not move; check destination and dock lock", 0, {}};
                    }
                    else
                    {
                        layout_save_pending_ = true;
                        result = SaveLayoutState()
                            ? CommandResult{CommandStatus::Success, "Workspace panel moved", 0,
                                  {{"location", request.location}}}
                            : CommandResult{CommandStatus::Failed,
                                  "Panel moved but workspace persistence failed", 0, {}};
                    }
                }
            }
            else if (request.kind == EditorWorkspaceCommandKind::Reset)
            {
                ResetWorkspaceToDefaults();
                result = SaveLayoutState()
                    ? CommandResult{CommandStatus::Success,
                          "Workspace defaults restored and saved", 0,
                          {{"layout_file", GetEditorLayoutPath()}}}
                    : CommandResult{CommandStatus::Failed,
                          "Workspace defaults restored but could not be saved", 0, {}};
            }
            else
            {
                result = SaveLayoutState()
                    ? CommandResult{CommandStatus::Success,
                          "Workspace layout saved", 0,
                          {{"layout_file", GetEditorLayoutPath()}}}
                    : CommandResult{CommandStatus::Failed,
                          "Could not persist workspace layout", 0, {}};
            }

            auto completion = std::move(request.completion);
            if (completion) completion(std::move(result));
        }
    }

    void EditorUI::FailQueuedWorkspaceCommands(std::string_view diagnostic)
    {
        std::deque<EditorWorkspaceCommandRequest> requests;
        {
            std::scoped_lock lock(workspace_command_mutex_);
            requests.swap(workspace_command_requests_);
        }
        if (pending_fullscreen_)
        {
            requests.push_back(std::move(*pending_fullscreen_));
            pending_fullscreen_.reset();
        }
        for (EditorWorkspaceCommandRequest &request : requests)
        {
            auto completion = std::move(request.completion);
            if (completion)
                completion({runtime::command::CommandStatus::Failed,
                            std::string{diagnostic}, 0, {}});
        }
    }

    void EditorUI::ResetWorkspaceToDefaults()
    {
        if (workspace_ == nullptr) return;
        (void)workspace_->ApplyLayoutState(default_workspace_state_);
        layout_save_pending_ = true;
    }

    bool EditorUI::EnqueuePanelCommand(EditorPanelCommandRequest request)
    {
        if (!request.completion)
        {
            return false;
        }
        std::scoped_lock lock(panel_command_mutex_);
        if (panel_command_requests_.size() >= kMaximumQueuedPanelCommands)
        {
            return false;
        }
        panel_command_requests_.push_back(std::move(request));
        return true;
    }

    void EditorUI::DrainPanelCommands()
    {
        std::deque<EditorPanelCommandRequest> requests;
        {
            std::scoped_lock lock(panel_command_mutex_);
            requests.swap(panel_command_requests_);
        }

        for (EditorPanelCommandRequest &request : requests)
        {
            runtime::command::CommandResult result;
            if (!workspace_promoted_ || workspace_ == nullptr)
            {
                result = {runtime::command::CommandStatus::Failed,
                          "Editor workspace is not available", 0, {}};
            }
            else if (request.kind == EditorPanelCommandKind::List)
            {
                std::ostringstream message;
                const auto &panels = workspace_->Model().Panels();
                for (std::size_t index = 0; index < panels.size(); ++index)
                {
                    if (index != 0)
                    {
                        message << '\n';
                    }
                    message << FormatPanelState(workspace_->Model(), panels[index]);
                }
                if (!panels.empty())
                {
                    message << '\n';
                }
                result = {runtime::command::CommandStatus::Success,
                          message.str(), 0,
                          {{"count", static_cast<std::uint64_t>(
                                         panels.size())}}};
            }
            else
            {
                WorkspacePanelState *const panel = workspace_->Model().FindPanel(request.id);
                if (panel == nullptr)
                {
                    result = {runtime::command::CommandStatus::NotFound,
                              "Unknown editor panel: " + request.id, 0, {}};
                }
                else if (request.kind == EditorPanelCommandKind::Show)
                {
                    workspace_->ShowPanel(request.id);
                    result = PanelResult(workspace_->Model(), *panel,
                                         "Editor panel shown", 0);
                }
                else if (!panel->open)
                {
                    result = {runtime::command::CommandStatus::Failed,
                              "Editor panel is not open: " + request.id, 0, {}};
                }
                else
                {
                    workspace_->FocusPanel(request.id);
                    result = PanelResult(workspace_->Model(), *panel,
                                         "Editor panel focused", 0);
                }
            }

            runtime::command::CommandCompletionSink completion =
                std::move(request.completion);
            if (completion)
            {
                completion(std::move(result));
            }
        }
    }

    void EditorUI::FailQueuedPanelCommands(std::string_view diagnostic)
    {
        std::deque<EditorPanelCommandRequest> requests;
        {
            std::scoped_lock lock(panel_command_mutex_);
            requests.swap(panel_command_requests_);
        }

        for (EditorPanelCommandRequest &request : requests)
        {
            runtime::command::CommandCompletionSink completion =
                std::move(request.completion);
            if (completion)
            {
                completion({runtime::command::CommandStatus::Failed,
                            std::string{diagnostic}, 0, {}});
            }
        }
    }

    std::unique_ptr<EditorPanelContent> EditorUI::BuildViewportPanel()
    {
        // No layout slot: this panel is hosted by the dock host, which owns its rectangle.
        // A slot here would put it in the per-frame layout pass as well and draw it twice.
        return std::make_unique<EditorViewportComponent>(
            init_info_.render_system, init_info_.window_system,
            init_info_.input_system, init_info_.camera_control_sink,
            init_info_.scene_selection_sink, actor_model_.get(),
            [this](const ui::UiImageId id, const graphics::RenderTargetView &view)
            { return RegisterRenderTargetImage(id, view); });
    }

    std::unique_ptr<EditorPanelContent> EditorUI::BuildCameraSettingsPanel()
    {
        return std::make_unique<EditorCameraSettingsComponent>(init_info_.camera_control_sink);
    }

    std::unique_ptr<EditorPanelContent> EditorUI::BuildWorldOutlinerPanel()
    {
        return std::make_unique<EditorWorldOutlinerComponent>(*actor_model_);
    }

    std::unique_ptr<EditorPanelContent> EditorUI::BuildActorInspectorPanel()
    {
        return std::make_unique<EditorActorInspectorComponent>(
            *actor_model_, init_info_.window_system, init_info_.input_system,
            init_info_.camera_control_sink);
    }

    bool EditorUI::BuildActorTools()
    {
        const bool any_dependency = init_info_.reflection_catalog != nullptr ||
                                     init_info_.actor_snapshot_source != nullptr ||
                                     init_info_.actor_edit_sink != nullptr;
        const bool all_dependencies = init_info_.reflection_catalog != nullptr &&
                                      init_info_.actor_snapshot_source != nullptr &&
                                      init_info_.actor_edit_sink != nullptr;
        if (!any_dependency)
        {
            KP_LOG("LogEditorUI", LOG_LEVEL_WARNING,
                   "actor inspection unavailable: Runtime reflection bridge is not published");
            return false;
        }
        if (!all_dependencies)
        {
            throw std::runtime_error(
                "actor inspection requires the reflection catalog, snapshot source, and edit sink");
        }

        actor_model_ = std::make_unique<ActorEditorModel>(
            init_info_.reflection_catalog, init_info_.actor_snapshot_source,
            init_info_.actor_edit_sink);
        return true;
    }

    std::unique_ptr<EditorPanelContent> EditorUI::BuildAssetBrowserPanel()
    {
        // The source is borrowed, and SetAssetCatalogSnapshotSource records it on init_info_
        // before promotion. A null source is a supported state: the browser then renders as
        // unavailable rather than not existing.
        asset_browser_model_.SetSource(init_info_.asset_catalog_source);
        // The one capture that is not user-requested, and the plan's only other permitted
        // one. It is synchronous and opens the archive, so it happens once, here, rather
        // than on any frame.
        (void)asset_browser_model_.Refresh();
        auto panel = std::make_unique<EditorAssetBrowserComponent>(asset_browser_model_);
        panel->SetOpenReferences(
            [this](std::string_view stable_key)
            {
                asset_reference_model_.SetRoot(std::string{stable_key});
                OpenAssetReferenceViewer();
            });
        return panel;
    }

    std::unique_ptr<EditorPanelContent> EditorUI::BuildAssetReferencePanel()
    {
        auto panel = std::make_unique<EditorAssetReferenceComponent>(
            asset_reference_model_);
        panel->SetLocateInBrowser(
            [this](std::string_view stable_key)
            {
                asset_browser_model_.Select(stable_key);
                if (workspace_ != nullptr)
                    workspace_->ShowPanel(scene::kAssetBrowserPanelId);
            });
        return panel;
    }

    void EditorUI::BuildWorkspace(runtime::command::CommandRegistry *command_registry,
                                  const bool actor_tools_available)
    {
        workspace_.reset();
        workspace_panels_.clear();
        scene_diagnostics_.reset();
        workspace_ = std::make_unique<EditorWorkspace>(
            scene::MakeSceneEditorWorkspacePreset(), "scene_editor");

        const auto add_panel = [this](std::string id, std::string title,
                                      std::unique_ptr<EditorPanelContent> panel,
                                      const bool open, std::optional<std::string> region)
        {
            if (panel == nullptr) return;
            EditorPanelContent *const content = panel.get();
            if (!workspace_->AddPanel(id, title, region,
                [content](ui::UiContext &context) { content->DrawContent(context); },
                [content](const bool visible) { content->Update(visible); },
                [content] { return content->OnCloseRequested(); },
                [content] { return content->PollCloseRequest(); }))
                throw std::runtime_error("could not register SceneEditor workspace panel: " + id);
            workspace_panels_.push_back(std::move(panel));
            if (!open) (void)workspace_->Model().SetOpen(id, false);
        };

        add_panel(std::string{scene::kViewportPanelId}, "Viewport", BuildViewportPanel(),
                  true, "viewport");
        if (actor_tools_available)
        {
            add_panel(std::string{scene::kWorldOutlinerPanelId}, "World Outliner",
                      BuildWorldOutlinerPanel(), true, "world_outliner");
            add_panel(std::string{scene::kActorInspectorPanelId}, "Actor Inspector",
                      BuildActorInspectorPanel(), true, "actor_inspector");
        }
        add_panel(std::string{scene::kCameraSettingsPanelId}, "Camera Settings",
                  BuildCameraSettingsPanel(), true, "camera_settings");
        scene_diagnostics_ = std::make_unique<scene::SceneEditorDiagnostics>(
            init_info_.render_system);
        const auto timings = [this]
        {
            runtime::Engine::FrameLoopMetrics frame{};
            if (init_info_.engine != nullptr)
                frame = init_info_.engine->GetFrameLoopMetrics();
            return scene::SceneEditorFrameMetrics{
                .frame_total_ms = frame.frame_total_ms,
                .game_wait_ms = frame.game_wait_ms,
                .render_work_ms = frame.render_work_ms,
                .frame_pacing_ms = frame.frame_pacing_ms,
                .game_tick_work_ms = frame.game_tick_work_ms,
                .game_tick_pacing_ms = frame.game_tick_pacing_ms,
                .ui_total_ms = GetLastRenderTimeMs(),
                .ui_build_ms = GetLastImGuiBuildTimeMs(),
                .ui_submit_ms = GetLastImGuiSubmitTimeMs()};
        };
        const auto register_image = [this](const ui::UiImageId id,
                                           const graphics::RenderTargetView &target)
        { (void)RegisterRenderTargetImage(id, target); };
        if (!scene_diagnostics_->RegisterPanels(*workspace_, timings, register_image))
            throw std::runtime_error("could not register SceneEditor diagnostic panels");
        add_panel(std::string{scene::kAssetBrowserPanelId}, "Asset Browser",
                  BuildAssetBrowserPanel(), false, "tool_row");

        ConsoleSources console_sources;
        if (auto *renderer = init_info_.render_system)
        {
            console_sources.lab = [renderer] { return renderer->GetShaderLabProgress(); };
            console_sources.graph = [renderer] { return renderer->GetPublishedGraph(); };
        }
        auto console_panel = std::make_unique<EditorConsoleComponent>(command_registry, std::move(console_sources));
        console_panel_ = console_panel.get();
        add_panel(std::string{scene::kConsolePanelId}, "Console", std::move(console_panel),
                  false, std::nullopt);
        add_panel(kEditorAssetReferenceViewerId, "Asset Reference Viewer",
                  BuildAssetReferencePanel(), false, std::nullopt);

        for (auto &contribution : workspace_panel_contributions_)
        {
            add_panel(std::move(contribution->id), std::move(contribution->title),
                      std::move(contribution->panel), contribution->open,
                      std::move(contribution->region));
        }
        workspace_panel_contributions_.clear();

        default_workspace_state_ = workspace_->CaptureLayoutState();
        const WorkspaceLayoutState loaded = loaded_workspace_state_.has_value()
            ? *loaded_workspace_state_
            : FromLegacyLayout(loaded_layout_state_, workspace_->Model());
        if (!workspace_->ApplyLayoutState(loaded))
            KP_LOG("LogEditorUI", LOG_LEVEL_WARNING,
                   "editor layout could not be applied to the workspace model");
        saved_workspace_state_ = workspace_->CaptureLayoutState();
        workspace_->SetSettingsExtension(72.0f, [this](ui::UiContext &context)
        {
            context.Section("PERSISTENCE");
            context.Text(GetEditorLayoutPath(), ui::UiTextRole::Muted);
            ui::UiControlDescriptor save_layout{};
            save_layout.id = "scene_editor.workspace.save";
            save_layout.label = "Save Layout";
            if (context.Button(save_layout).activated && !SaveLayoutState())
                KP_LOG("LogEditorUI", LOG_LEVEL_WARNING,
                       "could not save workspace layout from Settings");
            context.SameLine();
            ui::UiControlDescriptor reset_layout{};
            reset_layout.id = "scene_editor.workspace.reset";
            reset_layout.label = "Restore Defaults";
            if (context.Button(reset_layout).activated)
            {
                ResetWorkspaceToDefaults();
                if (!SaveLayoutState())
                    KP_LOG("LogEditorUI", LOG_LEVEL_WARNING,
                           "could not save default workspace layout from Settings");
            }
        });
        saved_workspace_state_ = workspace_->CaptureLayoutState();
        layout_save_pending_ = false;
        RegisterPanelCommands();
        RegisterWorkspaceCommands();
    }

    void EditorUI::BuildProfileBar(runtime::Engine *engine, MemoryStatsSampler *memory_sampler,
                                   render::RenderSystem *render_system)
    {
        auto profile_metrics = CreateEditorProfileMetrics(engine, memory_sampler, render_system);
        if (profile_metrics.empty())
        {
            return;
        }
        components_.push_back(
            std::make_unique<EditorProfileBarComponent>(std::move(profile_metrics)));
    }

    void EditorUI::PromoteToWorkspace()
    {
        if (workspace_promoted_)
        {
            return;
        }
        try
        {
            // Before building, so the first frame already uses the saved layout.
            LoadLayoutState();

            // Scene-dependent tools are deliberately created only after Runtime
            // promotes the prepared catalog to the render thread.
            const bool actor_tools_available = BuildActorTools();
            if (init_info_.asset_catalog_source == nullptr)
            {
                KP_LOG("LogEditorUI", LOG_LEVEL_WARNING,
                       "asset browser unavailable: the asset catalog source is not published");
            }
            BuildProfileBar(init_info_.engine, init_info_.memory_sampler,
                            init_info_.render_system);
            // Every workspace panel is one of the host's entries. That is what makes
            // moving one between docks an assignment rather than a change of owner.
            BuildWorkspace(init_info_.command_registry, actor_tools_available);
            // AFTER the host: the View menu is generated from the registered panels, so
            // building it first would produce an empty menu.
            BuildMenuBar(init_info_.render_system);
            workspace_promoted_ = true;
            loading_components_.clear();
            startup_loading_view_.reset();
            if (init_info_.input_system != nullptr)
            {
                console_hotkey_listener_ = init_info_.input_system->AddKeyListener(
                    [this](const KeyEvent &event)
                    {
                        if (event.action != GLFW_PRESS) return;
                        auto *const window = init_info_.window_system;
                        if (window && event.key == GLFW_KEY_F11 && event.mods == 0)
                        {
                            window->QueueFullscreenRequest(!window->IsFullscreen());
                            return;
                        }
                        if (window && window->IsFullscreen())
                        {
                            if (event.key == GLFW_KEY_ESCAPE) window->QueueFullscreenRequest(false);
                            return;
                        }
                        if (event.key != GLFW_KEY_GRAVE_ACCENT)
                            return;
                        const WorkspacePanelState *const console = workspace_
                            ? workspace_->Model().FindPanel(scene::kConsolePanelId) : nullptr;
                        const bool open = console != nullptr && console->open;
                        if (workspace_ != nullptr)
                        {
                            if (open) workspace_->ClosePanel(scene::kConsolePanelId);
                            else workspace_->ShowPanel(scene::kConsolePanelId);
                        }
                        if (!open && console_panel_ != nullptr)
                            console_panel_->RequestInputFocus();
                    });
            }

            saved_workspace_state_ = workspace_->CaptureLayoutState();
        }
        catch (...)
        {
            FailQueuedPanelCommands("Editor workspace promotion failed");
            FailQueuedWorkspaceCommands("Editor workspace promotion failed");
            panel_command_registrations_.clear();
            workspace_command_registrations_.clear();
            workspace_panel_contributions_.clear();
            components_.clear();
            actor_model_.reset();
            screenshot_service_.reset();
            workspace_.reset();
            workspace_panels_.clear();
            scene_diagnostics_.reset();
            loaded_layout_state_ = EditorLayoutState{};
            throw;
        }
    }

    void EditorUI::BeginClosing()
    {
        if (closing_)
        {
            return;
        }
        FailQueuedPanelCommands("Editor UI is closing");
        FailQueuedWorkspaceCommands("Editor UI is closing");
        panel_command_registrations_.clear();
        workspace_command_registrations_.clear();
        if (init_info_.input_system != nullptr && console_hotkey_listener_ != 0)
            init_info_.input_system->RemoveKeyListener(console_hotkey_listener_);
        console_hotkey_listener_ = 0;
        console_panel_ = nullptr;
        // Workspace components borrow Runtime services (the console, log, actor
        // tools, and screenshot bridge). Destroy them before RuntimeContext starts
        // releasing those services, while retaining the loading components and
        // ImGui backend for the visible closing stages.
        workspace_.reset();
        workspace_panels_.clear();
        scene_diagnostics_.reset();
        components_.clear();
        workspace_panel_contributions_.clear();
        actor_model_.reset();
        screenshot_service_.reset();
        presentation_host_.BeginClosing();
        closing_ = true;
    }

    void EditorUI::SetActorInspectionServices(
        const reflection::IReflectionCatalog *reflection_catalog,
        gameplay::IGameplayEditorSnapshotSource *actor_snapshot_source,
        gameplay::IGameplayEditorEditSink *actor_edit_sink)
    {
        if (workspace_promoted_)
        {
            throw std::runtime_error(
                "actor inspection services cannot change after workspace promotion");
        }
        init_info_.reflection_catalog = reflection_catalog;
        init_info_.actor_snapshot_source = actor_snapshot_source;
        init_info_.actor_edit_sink = actor_edit_sink;
    }

    void EditorUI::SetAssetCatalogSnapshotSource(asset::IAssetCatalogSnapshotSource *source)
    {
        // Same barrier as the actor services, and for the same reason: the browser reads
        // this once while the workspace is being built, so a late change could only mean
        // some panels were built against a different source than others.
        if (workspace_promoted_)
        {
            throw std::runtime_error(
                "the asset catalog source cannot change after workspace promotion");
        }
        init_info_.asset_catalog_source = source;
    }

    void EditorUI::SetActiveLevelAsset(asset::AssetID level_asset) noexcept
    {
        active_level_asset_pack_ = level_asset.IsValid()
                                        ? std::optional<std::uint64_t>{level_asset.Pack()}
                                        : std::nullopt;
    }

    void EditorUI::SetBackgroundColor(const ui::UiColor color)
    {
        presentation_host_.SetBackgroundColor(color);
    }

    void EditorUI::AddWorkspacePanel(
        std::string id, std::string title,
        std::unique_ptr<EditorPanelContent> panel, const bool open,
        std::optional<std::string> region)
    {
        if (workspace_promoted_ || panel == nullptr || id.empty() || title.empty())
            throw std::invalid_argument("invalid or late workspace panel contribution");
        if (std::any_of(workspace_panel_contributions_.begin(),
                        workspace_panel_contributions_.end(),
                        [&id](const auto &entry) { return entry->id == id; }))
            throw std::invalid_argument("duplicate workspace panel contribution id");

        auto contribution = std::make_unique<EditorWorkspacePanelContribution>();
        contribution->id = std::move(id);
        contribution->title = std::move(title);
        contribution->panel = std::move(panel);
        contribution->open = open;
        contribution->region = std::move(region);
        workspace_panel_contributions_.push_back(std::move(contribution));
    }

    bool EditorUI::RenderLoading()
    {
        return RenderActiveTree();
    }

    void EditorUI::Close()
    {
        // Detach the composition-owned hotkey before Runtime tears down InputSystem.
        FailQueuedPanelCommands("Editor UI is closed");
        FailQueuedWorkspaceCommands("Editor UI is closed");
        panel_command_registrations_.clear();
        workspace_command_registrations_.clear();
        if (init_info_.input_system != nullptr && console_hotkey_listener_ != 0)
            init_info_.input_system->RemoveKeyListener(console_hotkey_listener_);
        console_hotkey_listener_ = 0;
        console_panel_ = nullptr;
        workspace_.reset();
        workspace_panels_.clear();
        scene_diagnostics_.reset();
        components_.clear();
        workspace_panel_contributions_.clear();
        asset_reference_model_.Reset();
        active_level_asset_pack_.reset();
        loading_components_.clear();
        startup_loading_view_.reset();
        frame_startup_snapshot_.reset();
        frame_startup_snapshot_id_.reset();
        actor_model_.reset();
        // The panel rects described a tree that no longer exists.
        loaded_layout_state_ = EditorLayoutState{};
        workspace_promoted_ = false;
        closing_ = false;
        init_info_ = {};
        last_render_time_ms_ = 0.0;
        last_imgui_build_time_ms_ = 0.0;
        last_imgui_submit_time_ms_ = 0.0;
        screenshot_service_.reset();
        presentation_host_.Close();
    }

    void EditorUI::BeginDraw()
    {
        presentation_host_.BeginFrame(ui_observation_enabled_);
    }

    void EditorUI::EndDraw()
    {
        presentation_host_.EndFrame();
    }

    void EditorUI::SetUiObservationEnabled(const bool enabled) noexcept
    {
        ui_observation_enabled_ = enabled;
        if (!enabled)
        {
            presentation_host_.ClearLastObservation();
        }
    }

    bool EditorUI::RegisterRenderTargetImage(
        const ui::UiImageId id, const graphics::RenderTargetView &view)
    {
        return presentation_host_.RegisterRenderTargetImage(id, view);
    }

    bool EditorUI::Render()
    {
        const bool rendered = RenderActiveTree();
        presentation_host_.ClearFrameImages();
        return rendered;
    }

    void EditorUI::BuildLoadingTree()
    {
        loading_components_.clear();
        startup_loading_view_ = std::make_unique<startup::StartupLoadingView>();
        BuildStartupProfilerWindow();
    }

    void EditorUI::BuildStartupProfilerWindow()
    {
        loading_components_.push_back(std::make_unique<EditorStartupProfilerComponent>(
            [this] { return CaptureStartupSnapshotForFrame(); }, init_info_.memory_sampler));
    }

    runtime::StartupSnapshot EditorUI::CaptureStartupSnapshotForFrame()
    {
        const std::uint64_t frame = presentation_host_.Context().FrameId();
        if (!frame_startup_snapshot_id_ || *frame_startup_snapshot_id_ != frame)
        {
            frame_startup_snapshot_ = init_info_.startup_snapshot_source
                ? init_info_.startup_snapshot_source() : runtime::StartupSnapshot{};
            frame_startup_snapshot_id_ = frame;
        }
        return frame_startup_snapshot_.value_or(runtime::StartupSnapshot{});
    }

    void EditorUI::LoadLayoutState()
    {
        loaded_layout_state_ = EditorLayoutState{};
        loaded_workspace_state_.reset();

        std::string workspace_diagnostic;
        WorkspaceLayoutState workspace_state = ReadWorkspaceLayoutState(
            GetEditorLayoutPath(), "scene_editor", &workspace_diagnostic);
        if (workspace_diagnostic.empty() && !workspace_state.split_fractions.empty())
        {
            loaded_workspace_state_ = std::move(workspace_state);
            return;
        }

        std::string legacy_diagnostic;
        loaded_layout_state_ = ReadEditorLayoutState(GetEditorLayoutPath(), &legacy_diagnostic);
        if (!legacy_diagnostic.empty())
        {
            KP_LOG("LogEditorUI", LOG_LEVEL_WARNING, "editor layout: %s",
                   legacy_diagnostic.c_str());
        }
        else if (!workspace_diagnostic.empty() && !workspace_diagnostic.starts_with("invalid workspace layout"))
            KP_LOG("LogEditorUI", LOG_LEVEL_WARNING, "editor layout: %s",
                   workspace_diagnostic.c_str());
    }

    bool EditorUI::SaveLayoutState()
    {
        try
        {
            if (workspace_ == nullptr) return false;
            WriteWorkspaceLayoutState(GetEditorLayoutPath(), "scene_editor",
                                      workspace_->CaptureLayoutState());
            saved_workspace_state_ = workspace_->CaptureLayoutState();
            layout_save_pending_ = false;
            return true;
        }
        catch (const std::exception &e)
        {
            // A layout preference that cannot be saved must not take the editor down.
            KP_LOG("LogEditorUI", LOG_LEVEL_WARNING, "editor layout not saved (%s)", e.what());
            layout_save_pending_ = true;
            return false;
        }
    }

    void EditorUI::DrawFullscreenViewport(ui::UiContext &context)
    {
        const auto &viewport = context.Viewport();
        auto surface = context.Window({.id = "scene.viewport.fullscreen", .label = "Viewport",
            .fixed_geometry = true, .window_no_title_bar = true, .window_no_background = true,
            .window_no_border = true, .window_no_collapse = true,
            .window_no_saved_settings = true, .window_padding_zero = true},
            viewport.logical_origin, viewport.logical_extent);
        for (const auto &panel : workspace_panels_)
        {
            auto *scene = dynamic_cast<EditorViewportComponent *>(panel.get());
            const bool visible = scene && surface.ContentVisible();
            panel->Update(visible);
            if (visible) scene->DrawFullscreen(context);
        }
    }

    bool EditorUI::RenderActiveTree()
    {
        if (!presentation_host_.IsInitialized())
        {
            return false;
        }
        DrainPanelCommands();
        DrainWorkspaceCommands();
        const bool rendered = presentation_host_.RenderFrame(
            [this](ui::UiContext &context)
            {
                if (workspace_promoted_ && !closing_ && init_info_.window_system &&
                    init_info_.window_system->IsFullscreen())
                {
                    DrawFullscreenViewport(context);
                    return;
                }
                if (workspace_promoted_ && actor_model_)
                {
                    actor_model_->BeginFrame();
                    if (init_info_.scene_selection_sink != nullptr)
                    {
                        for (;;)
                        {
                            const std::optional<runtime::ScenePickResult> result =
                                init_info_.scene_selection_sink->ConsumeScenePickResult();
                            if (!result.has_value())
                            {
                                break;
                            }
                            if (result->hit)
                            {
                                (void)actor_model_->SelectActor(result->actor);
                            }
                            else
                            {
                                actor_model_->ClearSelection();
                            }
                        }
                    }
                }
                if (workspace_promoted_ && !closing_)
                {
                    for (const auto &component : components_)
                    {
                        if (dynamic_cast<EditorProfileBarComponent *>(component.get()) != nullptr)
                            continue;
                        component->RenderWithContext(presentation_host_.Context());
                    }

                    const ui::UiViewportInfo &viewport = context.Viewport();
                    const float footer_height = std::any_of(components_.begin(), components_.end(),
                        [](const auto &component)
                        { return dynamic_cast<EditorProfileBarComponent *>(component.get()) != nullptr; })
                        ? EditorProfileBarComponent::MeasurePreferredHeightPx() : 0.0f;
                    if (workspace_ != nullptr)
                        workspace_->Render(context, {viewport.logical_origin.x,
                            viewport.logical_origin.y, viewport.logical_extent.x,
                            std::max(0.0f, viewport.logical_extent.y - footer_height)});

                    for (const auto &component : components_)
                    {
                        auto *const profile = dynamic_cast<EditorProfileBarComponent *>(component.get());
                        if (profile == nullptr) continue;
                        profile->ApplyLayout(EditorRect{viewport.logical_origin.x,
                            viewport.logical_origin.y + viewport.logical_extent.y - footer_height,
                            viewport.logical_extent.x, footer_height});
                        profile->RenderWithContext(context);
                    }
                    if (workspace_ != nullptr &&
                        workspace_->CaptureLayoutState() != saved_workspace_state_ &&
                        !workspace_->LayoutInteractionActive())
                        layout_save_pending_ = true;
                    if (layout_save_pending_)
                        (void)SaveLayoutState();
                }
                else
                {
                    if (startup_loading_view_ != nullptr)
                    {
                        const runtime::StartupSnapshot snapshot = CaptureStartupSnapshotForFrame();
                        startup_loading_view_->Draw(presentation_host_.Context(),
                            startup::BuildEditorLoadingViewModel(snapshot), glow_enabled_);
                    }
                    for (const auto &component : loading_components_)
                    {
                        component->DrawContent(presentation_host_.Context());
                    }
                }
            },
            [this](IEditorImguiRenderer &renderer)
            {
                if (init_info_.render_system == nullptr) return;
                const auto prepared = init_info_.render_system->GetEditorPresentationAssets();
                const auto program = prepared != nullptr
                                         ? prepared->GetEditorUiBloomProgram() : nullptr;
                const auto vertex = program != nullptr
                    ? prepared->Get<asset::ShaderResource>(program->GetData(
                          ShaderStage::SHADER_STAGE_VERTEX, ShaderFormat::SHADER_FORMAT_GLSL))
                    : nullptr;
                const auto fragment = program != nullptr
                    ? prepared->Get<asset::ShaderResource>(program->GetData(
                          ShaderStage::SHADER_STAGE_FRAGMENT, ShaderFormat::SHADER_FORMAT_GLSL))
                    : nullptr;
                renderer.SetBloomShaders(vertex != nullptr ? vertex->data.get() : nullptr,
                                         fragment != nullptr ? fragment->data.get() : nullptr);
            }, ui_observation_enabled_);
        last_imgui_build_time_ms_ = presentation_host_.LastBuildTimeMs();
        last_imgui_submit_time_ms_ = presentation_host_.LastSubmitTimeMs();
        last_render_time_ms_ = presentation_host_.LastRenderTimeMs();
        return rendered;
    }

    EditorUI::~EditorUI() = default;

}
