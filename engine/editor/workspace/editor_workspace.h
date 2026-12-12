#ifndef KPENGINE_EDITOR_WORKSPACE_H
#define KPENGINE_EDITOR_WORKSPACE_H

#include <functional>
#include <string>
#include <string_view>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "editor/ui/component/editor_panel_content.h"
#include "editor_workspace_model.h"
#include "editor/ui/api/editor_ui/ui_snapshot.h"

namespace kpengine::editor::ui { class UiContext; }

namespace kpengine::editor
{
    class EditorWorkspace final
    {
    public:
        explicit EditorWorkspace(WorkspaceLayoutPreset preset, std::string workspace_id = "workspace");
        bool AddPanel(std::string id, std::string title,
                      std::optional<std::string> region,
                      std::function<void(ui::UiContext &)> draw,
                      std::function<void(bool)> update = {},
                      std::function<EditorPanelCloseDecision()> request_close = {},
                      std::function<EditorPanelCloseDecision()> poll_close = {});
        void ShowPanel(std::string_view id);
        void FocusPanel(std::string_view id);
        void ClosePanel(std::string_view id);
        void OpenSettings() noexcept { settings_open_ = true; }
        void ToggleSettings() noexcept { settings_open_ = !settings_open_; }
        bool SettingsOpen() const noexcept { return settings_open_; }
        void SetSettingsExtension(float height,
                                  std::function<void(ui::UiContext &)> draw);
        void Render(ui::UiContext &context);
        void Render(ui::UiContext &context, const WorkspaceRect &area);
        EditorWorkspaceModel &Model() noexcept { return model_; }
        WorkspaceLayoutState CaptureLayoutState() const { return model_.CaptureLayoutState(); }
        bool ApplyLayoutState(const WorkspaceLayoutState &state)
        { return model_.ApplyLayoutState(state); }
        bool LayoutInteractionActive() const noexcept
        { return !active_split_.empty() || panel_dragging_ || !moving_window_.empty() || settings_slider_active_; }
        ui::UiWorkspaceSnapshot Snapshot() const;

    private:
        enum class ActionKind { Close, Float, Move, Show, Select, LockPanel, LockRegion };
        struct PendingAction
        {
            ActionKind kind;
            std::string panel;
            std::string region;
            bool locked = false;
            WorkspaceRect floating_bounds{};
        };
        void ResolvePanelDrop(ui::UiContext &context, const WorkspaceRect &area);
        void DrawWorkspaceHighlights(ui::UiContext &context);
        void RenderSplitters(ui::UiContext &context);
        void PollDeferredCloses();
        void ApplyCloseDecision(std::string_view id, EditorPanelCloseDecision decision);
        void CommitActions();
        std::string MakeId(std::string_view local_id) const;
        std::string workspace_id_;
        EditorWorkspaceModel model_;
        std::unordered_map<std::string, std::function<void(ui::UiContext &)>> draw_;
        std::unordered_map<std::string, std::function<void(bool)>> update_;
        std::unordered_map<std::string, std::function<EditorPanelCloseDecision()>> request_close_;
        std::unordered_map<std::string, std::function<EditorPanelCloseDecision()>> poll_close_;
        std::unordered_set<std::string> deferred_closes_;
        bool settings_open_ = false;
        float settings_extension_height_ = 0.0f;
        std::function<void(ui::UiContext &)> settings_extension_;
        bool settings_slider_active_ = false;
        std::string pending_focus_panel_;
        std::vector<PendingAction> pending_actions_;
        std::vector<WorkspaceRect> floating_bounds_;
        std::vector<std::string> highlighted_regions_;
        std::vector<std::pair<std::string, WorkspaceRect>> highlighted_panels_;
        std::string drag_candidate_;
        std::string moving_window_;
        bool panel_dragging_ = false;
        float drag_press_x_ = 0.0f;
        float drag_press_y_ = 0.0f;
        bool pending_panel_release_ = false;
        std::string pending_panel_id_;
        float panel_release_x_ = 0.0f;
        float panel_release_y_ = 0.0f;
        std::string active_split_;
        float split_start_fraction_ = 0.0f;
    };
}

#endif
