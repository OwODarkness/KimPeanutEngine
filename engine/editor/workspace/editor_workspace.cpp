#include "editor_workspace.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "editor/ui/api/editor_ui/ui_backend.h"

namespace kpengine::editor
{
    EditorWorkspace::EditorWorkspace(WorkspaceLayoutPreset preset, std::string workspace_id)
        : workspace_id_(std::move(workspace_id)), model_(std::move(preset))
    {}

    std::string EditorWorkspace::MakeId(const std::string_view local_id) const
    {
        return workspace_id_ + "." + std::string{local_id};
    }

    bool EditorWorkspace::AddPanel(std::string id, std::string title,
                                   std::optional<std::string> region,
                                   std::function<void(ui::UiContext &)> draw,
                                   std::function<void(bool)> update,
                                   std::function<EditorPanelCloseDecision()> request_close,
                                   std::function<EditorPanelCloseDecision()> poll_close)
    {
        if (!draw || !model_.AddPanel(id, std::move(title), std::move(region))) return false;
        draw_.emplace(id, std::move(draw));
        if (update) update_.emplace(id, std::move(update));
        if (request_close) request_close_.emplace(id, std::move(request_close));
        if (poll_close) poll_close_.emplace(std::move(id), std::move(poll_close));
        return true;
    }

    void EditorWorkspace::ShowPanel(const std::string_view id)
    {
        deferred_closes_.erase(std::string{id});
        (void)model_.SetOpen(id, true);
        (void)model_.Select(id);
        pending_focus_panel_ = id;
    }

    void EditorWorkspace::FocusPanel(const std::string_view id)
    {
        const WorkspacePanelState *const panel = model_.FindPanel(id);
        if (panel == nullptr || !panel->open) return;
        if (panel->region) (void)model_.Select(id);
        pending_focus_panel_ = id;
    }

    void EditorWorkspace::ClosePanel(const std::string_view id)
    {
        const WorkspacePanelState *const panel = model_.FindPanel(id);
        if (panel == nullptr || !panel->open) return;
        const auto request = request_close_.find(std::string{id});
        ApplyCloseDecision(id, request == request_close_.end()
            ? EditorPanelCloseDecision::Accept : request->second());
    }

    void EditorWorkspace::ApplyCloseDecision(const std::string_view id,
                                             const EditorPanelCloseDecision decision)
    {
        switch (decision)
        {
        case EditorPanelCloseDecision::Accept:
            deferred_closes_.erase(std::string{id});
            (void)model_.SetOpen(id, false);
            break;
        case EditorPanelCloseDecision::Defer:
            deferred_closes_.insert(std::string{id});
            break;
        case EditorPanelCloseDecision::Cancel:
            deferred_closes_.erase(std::string{id});
            break;
        case EditorPanelCloseDecision::NoDecision:
        default:
            break;
        }
    }

    void EditorWorkspace::PollDeferredCloses()
    {
        for (auto iterator = deferred_closes_.begin(); iterator != deferred_closes_.end();)
        {
            const std::string id = *iterator;
            const auto poll = poll_close_.find(id);
            if (poll == poll_close_.end())
            {
                iterator = deferred_closes_.erase(iterator);
                continue;
            }
            const EditorPanelCloseDecision decision = poll->second();
            if (decision == EditorPanelCloseDecision::Accept ||
                decision == EditorPanelCloseDecision::Cancel)
            {
                iterator = deferred_closes_.erase(iterator);
                if (decision == EditorPanelCloseDecision::Accept)
                    (void)model_.SetOpen(id, false);
                continue;
            }
            ++iterator;
        }
    }

    void EditorWorkspace::SetSettingsExtension(
        const float height, std::function<void(ui::UiContext &)> draw)
    {
        settings_extension_height_ = std::isfinite(height) ? std::max(0.0f, height) : 0.0f;
        settings_extension_ = std::move(draw);
    }

    ui::UiWorkspaceSnapshot EditorWorkspace::Snapshot() const
    {
        ui::UiWorkspaceSnapshot snapshot;
        snapshot.id = workspace_id_;
        const WorkspaceLayoutPreset &preset = model_.Preset();
        if (preset.root >= 0 && static_cast<std::size_t>(preset.root) < preset.splits.size())
            snapshot.root = preset.splits[static_cast<std::size_t>(preset.root)].id;

        snapshot.regions.reserve(preset.regions.size());
        for (const WorkspaceRegion &region : preset.regions)
        {
            ui::UiWorkspaceRegionSnapshot entry{.id = region.id, .label = region.label,
                .locked = model_.IsRegionLocked(region.id)};
            if (const WorkspaceRect *const bounds = model_.RegionBounds(region.id);
                bounds != nullptr && !bounds->IsEmpty())
            {
                entry.bounds = {{bounds->x, bounds->y},
                                {bounds->x + bounds->width, bounds->y + bounds->height}};
                entry.has_bounds = true;
            }
            for (const WorkspacePanelState &panel : model_.Panels())
            {
                if (panel.open && panel.region == region.id)
                    entry.tabs.push_back(panel.id);
            }
            const std::string_view active = model_.ActivePanel(region.id);
            if (!active.empty()) entry.active_tab = std::string{active};
            snapshot.regions.push_back(std::move(entry));
        }

        const auto child_id = [&preset](const int child) -> std::string
        {
            if (child >= 0)
                return static_cast<std::size_t>(child) < preset.splits.size()
                    ? preset.splits[static_cast<std::size_t>(child)].id : std::string{};
            const std::size_t region = static_cast<std::size_t>(-child - 1);
            return region < preset.regions.size() ? preset.regions[region].id : std::string{};
        };
        snapshot.splits.reserve(preset.splits.size());
        for (const WorkspaceSplit &split : preset.splits)
        {
            ui::UiWorkspaceSplitSnapshot entry{.id = split.id,
                .axis = split.axis == WorkspaceAxis::Horizontal
                    ? ui::UiWorkspaceAxis::Horizontal : ui::UiWorkspaceAxis::Vertical,
                .requested_ratio = split.fraction, .resolved_ratio = split.fraction};
            entry.children = {child_id(split.first), child_id(split.second)};
            if (const WorkspaceRect *const bounds = model_.SplitBounds(split.id);
                bounds != nullptr && !bounds->IsEmpty())
            {
                entry.bounds = {{bounds->x, bounds->y},
                                {bounds->x + bounds->width, bounds->y + bounds->height}};
                entry.has_bounds = true;
                const int first = split.first;
                const WorkspaceRect *first_bounds = first >= 0
                    ? model_.SplitBounds(preset.splits[static_cast<std::size_t>(first)].id)
                    : model_.RegionBounds(preset.regions[static_cast<std::size_t>(-first - 1)].id);
                if (first_bounds != nullptr)
                {
                    const float extent = split.axis == WorkspaceAxis::Horizontal
                        ? bounds->width : bounds->height;
                    const float resolved = split.axis == WorkspaceAxis::Horizontal
                        ? first_bounds->width : first_bounds->height;
                    if (extent > 0.0F) entry.resolved_ratio = resolved / extent;
                }
            }
            snapshot.splits.push_back(std::move(entry));
        }

        snapshot.panels.reserve(model_.Panels().size());
        for (const WorkspacePanelState &panel : model_.Panels())
        {
            ui::UiWorkspacePanelSnapshot entry{.id = panel.id, .title = panel.title,
                .region = panel.region, .open = panel.open,
                .locked = model_.IsLocked(panel.id)};
            if (panel.region)
            {
                entry.active = model_.ActivePanel(*panel.region) == panel.id;
                if (const WorkspaceRect *const bounds = model_.RegionBounds(*panel.region);
                    bounds != nullptr && !bounds->IsEmpty())
                {
                    entry.bounds = {{bounds->x, bounds->y},
                                    {bounds->x + bounds->width, bounds->y + bounds->height}};
                    entry.has_bounds = panel.open && entry.active;
                }
            }
            else if (panel.floating_bounds.width > 0.0F && panel.floating_bounds.height > 0.0F)
            {
                const WorkspaceRect &bounds = panel.floating_bounds;
                entry.bounds = {{bounds.x, bounds.y},
                                {bounds.x + bounds.width, bounds.y + bounds.height}};
                entry.has_bounds = panel.open;
            }
            snapshot.panels.push_back(std::move(entry));
        }
        return snapshot;
    }

    void EditorWorkspace::Render(ui::UiContext &context)
    {
        const ui::UiViewportInfo &viewport = context.Viewport();
        Render(context, {viewport.logical_origin.x, viewport.logical_origin.y,
                         viewport.logical_extent.x, viewport.logical_extent.y});
    }

    void EditorWorkspace::Render(ui::UiContext &context, const WorkspaceRect &area)
    {
        const std::string focus_panel = std::exchange(pending_focus_panel_, {});
        pending_actions_.clear();
        pending_panel_release_ = false;
        pending_panel_id_.clear();
        moving_window_.clear();
        floating_bounds_.clear();
        highlighted_regions_.clear();
        highlighted_panels_.clear();
        settings_slider_active_ = false;
        for (const WorkspacePanelState &panel : model_.Panels())
        {
            const auto update = update_.find(panel.id);
            if (update == update_.end()) continue;
            const bool candidate = panel.open &&
                (!panel.region || model_.ActivePanel(*panel.region) == panel.id);
            if (!candidate) update->second(false);
        }
        const float settings_height = 58.0f +
            static_cast<float>(model_.Preset().splits.size()) * 34.0f +
            static_cast<float>(model_.Panels().size()) * 32.0f + settings_extension_height_;
        const float available_height = area.height;
        const float visible_settings_height = settings_open_
            ? std::min(settings_height, available_height) : 0.0f;
        const float workspace_top = visible_settings_height;
        model_.Resolve({area.x, area.y + workspace_top, area.width,
                        std::max(0.0f, area.height - workspace_top)});

        if (settings_open_ && visible_settings_height > 0.0f)
        {
            auto settings = context.Window({.id = MakeId("settings.panel"),
                .label = "Workspace Settings", .fixed_geometry = true,
                .window_no_title_bar = true, .window_no_collapse = true,
                .window_no_saved_settings = true, .window_no_bring_to_front = true,
                .window_padding_zero = true},
                {area.x, area.y},
                {std::min(560.0f, area.width), visible_settings_height});
            if (settings.ContentVisible())
            {
                context.Section("SPLITTERS");
                for (const WorkspaceSplit &split : model_.Preset().splits)
                {
                    const double value = split.fraction;
                    const auto [minimum, maximum] = model_.SplitFractionRange(split.id);
                    const auto edit = context.Slider<double>(
                        {.id = MakeId("split." + split.id), .label = split.id},
                        value, minimum, maximum);
                    settings_slider_active_ = settings_slider_active_ || edit.active;
                    if (edit.hovered)
                    {
                        const auto collect = [this](const auto &self, const int child) -> void
                        {
                            if (child >= 0)
                            {
                                const WorkspaceSplit &nested = model_.Preset().splits[
                                    static_cast<std::size_t>(child)];
                                self(self, nested.first);
                                self(self, nested.second);
                                return;
                            }
                            const std::size_t index = static_cast<std::size_t>(-child - 1);
                            if (index >= model_.Preset().regions.size()) return;
                            const std::string &region = model_.Preset().regions[index].id;
                            const bool registered = std::any_of(model_.Panels().begin(),
                                model_.Panels().end(), [&region](const WorkspacePanelState &panel)
                                { return panel.region == region; });
                            if (registered && std::find(highlighted_regions_.begin(),
                                highlighted_regions_.end(), region) == highlighted_regions_.end())
                                highlighted_regions_.push_back(region);
                        };
                        collect(collect, split.first);
                        collect(collect, split.second);
                    }
                    if (edit.changed)
                        model_.SetSplitFraction(split.id, static_cast<float>(edit.value));
                }
                context.Section("PANELS");
                for (WorkspacePanelState &panel : model_.Panels())
                {
                    const auto edit = context.Checkbox(
                        {.id = MakeId("panel." + panel.id), .label = panel.title}, panel.open);
                    if (edit.hovered && panel.region &&
                        std::find(highlighted_regions_.begin(), highlighted_regions_.end(),
                                  *panel.region) == highlighted_regions_.end())
                        highlighted_regions_.push_back(*panel.region);
                    else if (edit.hovered && !panel.region &&
                             !panel.floating_bounds.IsEmpty())
                        highlighted_panels_.emplace_back(panel.id, panel.floating_bounds);
                    if (edit.changed)
                    {
                        if (edit.value) ShowPanel(panel.id);
                        else ClosePanel(panel.id);
                    }
                }
                if (settings_extension_) settings_extension_(context);
            }
        }

        for (WorkspacePanelState &panel : model_.Panels())
        {
            if (!panel.open || panel.region || panel.floating_bounds.IsEmpty()) continue;
            WorkspaceRect &rect = panel.floating_bounds;
            rect.width = std::min(rect.width, area.width);
            rect.height = std::min(rect.height, area.height);
            const float visible_width = std::min({96.0f, rect.width, area.width});
            const float visible_height = std::min({44.0f, rect.height, area.height});
            rect.x = std::clamp(rect.x, area.x - rect.width + visible_width,
                                area.x + area.width - visible_width);
            rect.y = std::clamp(rect.y, area.y,
                                area.y + area.height - visible_height);
        }

        for (const WorkspaceRegion &region : model_.Preset().regions)
        {
            const WorkspaceRect *bounds = model_.RegionBounds(region.id);
            if (bounds == nullptr || bounds->width <= 1.0f || bounds->height <= 1.0f) continue;
            const std::string window_id = MakeId("region." + region.id);
            const std::string_view active_panel_id = model_.ActivePanel(region.id);
            auto window = context.Window({.id = window_id, .label = region.label,
                                          .fixed_geometry = true, .window_no_title_bar = true,
                                          .window_no_collapse = true,
                                          .window_no_saved_settings = true,
                                          .window_no_bring_to_front = true,
                                          .request_focus = !focus_panel.empty() && active_panel_id == focus_panel},
                {bounds->x, bounds->y},
                {bounds->width, bounds->height});
            if (!window.ContentVisible())
            {
                const auto update = update_.find(std::string{active_panel_id});
                if (update != update_.end()) update->second(false);
                continue;
            }
            std::vector<WorkspacePanelState *> members;
            for (WorkspacePanelState &panel : model_.Panels())
                if (panel.open && panel.region && *panel.region == region.id)
                    members.push_back(&panel);
            if (members.empty())
            {
                context.Text("No panels in this region");
                continue;
            }
            const bool region_locked = model_.IsRegionLocked(region.id);
            const std::string lock_id = MakeId("lock.region." + region.id);
            for (WorkspacePanelState *panel : members)
            {
                const bool active = model_.ActivePanel(region.id) == panel->id;
                const std::string tab_id = MakeId("tab." + panel->id);
                const float tab_width = std::max(76.0f,
                    static_cast<float>(panel->title.size()) * 8.0f + 32.0f);
                const ui::UiColor color = active ? ui::UiColor{0.16f, 0.19f, 0.23f, 1.0f}
                                                 : ui::UiColor{0.08f, 0.12f, 0.15f, 1.0f};
                std::vector<ui::UiCanvasPrimitive> marks{
                    {.kind = ui::UiCanvasPrimitiveKind::FilledRect,
                     .second = {1.0f, 1.0f}, .color = color,
                     .radius = 3.0f},
                    {.kind = ui::UiCanvasPrimitiveKind::Text,
                     .first = {8.0f / tab_width, 0.5f},
                     .color = {0.78f, 0.84f, 0.88f, 1.0f}, .text = panel->title,
                     .text_anchor = {0.0f, 0.5f}},
                    {.kind = ui::UiCanvasPrimitiveKind::Text,
                     .first = {(tab_width - 10.0f) / tab_width, 0.5f},
                     .color = {0.78f, 0.84f, 0.88f, 1.0f}, .text = "×",
                     .text_anchor = {0.5f, 0.5f}}};
                const float close_start = (tab_width - 22.0f) / tab_width;
                const auto tab = context.Canvas({.id = tab_id, .label = panel->title,
                                                 .description = "Drag to a tab strip to dock, or away to float",
                                                 .semantic_actions = {ui::UiActionKind::Select,
                                                                      ui::UiActionKind::Close},
                                                 .semantic_role = ui::UiRole::Tab,
                                                 .semantic_selected = active},
                                                {tab_width, 28.0f}, std::move(marks));
                const float px = tab.pointer_position.x, py = tab.pointer_position.y;
                const bool close_hit = tab.normalized_pointer.x >= close_start;
                if (tab.pressed && !close_hit)
                {
                    if (model_.IsRegionLocked(region.id))
                        pending_actions_.push_back({ActionKind::Select, panel->id, {}});
                    else
                    {
                        drag_candidate_ = panel->id;
                        drag_press_x_ = px;
                        drag_press_y_ = py;
                        panel_dragging_ = false;
                    }
                }
                if (drag_candidate_ == panel->id && tab.dragging &&
                    std::hypot(px - drag_press_x_, py - drag_press_y_) >= 6.0f)
                    panel_dragging_ = true;
                if (drag_candidate_ == panel->id && tab.cancelled)
                {
                    drag_candidate_.clear();
                    panel_dragging_ = false;
                }
                if (tab.released && tab.hovered && close_hit && drag_candidate_.empty())
                {
                    pending_actions_.push_back({ActionKind::Close, panel->id, {}});
                    drag_candidate_.clear();
                    panel_dragging_ = false;
                }
                else if (drag_candidate_ == panel->id && tab.released)
                {
                    if (!panel_dragging_)
                        pending_actions_.push_back({ActionKind::Select, panel->id, {}});
                    else
                    {
                        pending_panel_release_ = true;
                        pending_panel_id_ = panel->id;
                        panel_release_x_ = px;
                        panel_release_y_ = py;
                    }
                    drag_candidate_.clear();
                    panel_dragging_ = false;
                }
                context.SameLine();
            }
            context.RightAlignNextItem(54.0f);
            const auto lock = context.CanvasInteractive({.id = lock_id,
                .label = region_locked ? "Unlock dock" : "Lock dock",
                .description = "Toggle whether panels can be moved from this dock",
                .semantic_actions = {ui::UiActionKind::Activate},
                .semantic_role = ui::UiRole::Button}, {54.0f, 28.0f},
                [region_locked](const ui::UiCanvasResult &)
                {
                    const ui::UiColor color{0.78f, 0.84f, 0.88f, 1.0f};
                    const float shackle_y = region_locked ? 0.405f : 0.343f;
                    return std::vector<ui::UiCanvasPrimitive>{
                        {.kind = ui::UiCanvasPrimitiveKind::Circle,
                         .first = {0.5f, shackle_y}, .color = color,
                         .thickness = 2.0f, .radius = 0.077f},
                        {.kind = region_locked ? ui::UiCanvasPrimitiveKind::FilledRect
                                               : ui::UiCanvasPrimitiveKind::Rect,
                         .first = {0.428f, 0.454f}, .second = {0.572f, 0.676f},
                         .color = color, .thickness = 2.0f, .radius = 2.0f}};
                });
            if (lock.released)
                pending_actions_.push_back({ActionKind::LockRegion, {}, region.id,
                                            !region_locked});
            const std::string_view active_id = model_.ActivePanel(region.id);
            const auto active_panel = std::find_if(members.begin(), members.end(),
                [active_id](const WorkspacePanelState *panel) { return panel->id == active_id; });
            if (active_panel != members.end())
            {
                const auto update = update_.find((*active_panel)->id);
                if (update != update_.end()) update->second(true);
                auto panel_scope = context.Node({.id = MakeId("panel." + (*active_panel)->id),
                                                 .label = (*active_panel)->title},
                                                ui::UiRole::Panel, true);
                if (const auto it = draw_.find((*active_panel)->id); it != draw_.end()) it->second(context);
            }
        }

        for (WorkspacePanelState &panel : model_.Panels())
        {
            if (!panel.open || panel.region) continue;
            const std::string window_id = MakeId("float." + panel.id);
            const auto panel_index = static_cast<float>(&panel - model_.Panels().data());
            const bool has_geometry = panel.floating_bounds.width > 0.0f &&
                                      panel.floating_bounds.height > 0.0f;
            const float offset = has_geometry ? 0.0f :
                std::min(30.0f * panel_index, 0.25f * std::min(area.width, area.height));
            const bool panel_locked = model_.IsLocked(panel.id);
            bool window_open = true;
            auto window = context.Window({.id = window_id, .label = panel.title,
                                          .fixed_geometry = panel_locked,
                                          .preserve_geometry = !panel_locked,
                                          .window_no_saved_settings = true,
                                          .window_lock_toggle = true,
                                          .window_locked = panel_locked,
                                          .request_focus = panel.id == focus_panel}, window_open,
                {has_geometry ? panel.floating_bounds.x + offset :
                                area.x + area.width * 0.2f + offset,
                 has_geometry ? panel.floating_bounds.y + offset :
                                area.y + area.height * 0.2f + offset},
                {has_geometry ? panel.floating_bounds.width : area.width * 0.45f,
                 has_geometry ? panel.floating_bounds.height : area.height * 0.45f});
            if (window.LockToggled())
                pending_actions_.push_back({ActionKind::LockPanel, panel.id, {},
                                            !panel_locked});
            if (!window_open)
                pending_actions_.push_back({ActionKind::Close, panel.id, {}});
            if (window_open && !panel_locked)
            {
                const auto move = context.CurrentWindowMove();
                if (move == ui::UiWindowMove::Dragging) moving_window_ = panel.id;
                if (move == ui::UiWindowMove::Released)
                {
                    const auto pointer = context.PointerPosition();
                    pending_panel_release_ = true;
                    pending_panel_id_ = panel.id;
                    panel_release_x_ = pointer.x;
                    panel_release_y_ = pointer.y;
                }
            }
            if (const auto rect = context.WindowBounds(window_id))
            {
                panel.floating_bounds = {rect->min.x, rect->min.y,
                    rect->max.x - rect->min.x, rect->max.y - rect->min.y};
                floating_bounds_.push_back({rect->min.x, rect->min.y,
                    rect->max.x - rect->min.x, rect->max.y - rect->min.y});
            }
            const bool content_visible = window.ContentVisible();
            const auto update = update_.find(panel.id);
            if (update != update_.end()) update->second(content_visible);
            if (!content_visible) continue;
            auto panel_scope = context.Node({.id = MakeId("panel." + panel.id),
                                              .label = panel.title},
                                             ui::UiRole::Panel, true);
            if (const auto it = draw_.find(panel.id); it != draw_.end()) it->second(context);
        }

        ResolvePanelDrop(context, area);
        DrawWorkspaceHighlights(context);
        PollDeferredCloses();
        RenderSplitters(context);
        CommitActions();
    }

    void EditorWorkspace::ResolvePanelDrop(ui::UiContext &context, const WorkspaceRect &area)
    {
        const auto &id = pending_panel_release_ ? pending_panel_id_ :
                         panel_dragging_ ? drag_candidate_ : moving_window_;
        if (id.empty()) return;
        const auto *panel = model_.FindPanel(id);
        if (!panel || !panel->open || model_.IsLocked(id)) return;
        const auto pointer = context.PointerPosition();
        const float x = pending_panel_release_ ? panel_release_x_ : pointer.x;
        const float y = pending_panel_release_ ? panel_release_y_ : pointer.y;
        if (area.IsEmpty() || !area.Contains(x, y)) return;
        for (const auto &other : model_.Panels())
            if (other.id != id && other.open && !other.region && other.floating_bounds.Contains(x, y))
                return;

        // The strip accepts a tab. The body stays available for placing a floating window.
        constexpr float strip_height = 40.0f;
        for (const auto &region : model_.Preset().regions)
        {
            const auto *rect = model_.RegionBounds(region.id);
            if (!rect || rect->IsEmpty() || !rect->Contains(x, y)) continue;
            if (y > rect->y + strip_height && !model_.ActivePanel(region.id).empty()) break;
            if (model_.IsRegionLocked(region.id)) return;
            if (!pending_panel_release_) highlighted_regions_.push_back(region.id);
            else if (panel->region == region.id)
                pending_actions_.push_back({ActionKind::Select, id, {}});
            else pending_actions_.push_back({ActionKind::Move, id, region.id});
            return;
        }
        if (!pending_panel_release_ || !panel->region) return;
        const auto previous = panel->floating_bounds;
        const float width = std::min(area.width, previous.IsEmpty() ? area.width * 0.45f : previous.width);
        const float height = std::min(area.height, previous.IsEmpty() ? area.height * 0.45f : previous.height);
        const float left = std::clamp(x - width * 0.25f, area.x, area.x + area.width - width);
        const float top = std::clamp(y - 12.0f, area.y, area.y + area.height - height);
        pending_actions_.push_back({ActionKind::Float, id, {}, false, {left, top, width, height}});
    }

    void EditorWorkspace::DrawWorkspaceHighlights(ui::UiContext &context)
    {
        const auto draw_outline = [this, &context](const std::string &id,
                                                   const std::string &label,
                                                   const WorkspaceRect &target,
                                                   const std::span<const WorkspaceRect> occlusions)
        {
            const std::vector<WorkspaceRect> exposed = SubtractOcclusions(target, occlusions);
            for (std::size_t index = 0; index < exposed.size(); ++index)
            {
                const WorkspaceRect &piece = exposed[index];
                if (piece.width <= 1.0f || piece.height <= 1.0f) continue;
                const std::string window_id = MakeId("highlight." + id + "." +
                                                     std::to_string(index));
                auto overlay = context.Window({.id = window_id, .label = "Workspace Highlight",
                    .fixed_geometry = true, .window_no_title_bar = true,
                    .window_no_background = true, .window_no_border = true,
                    .window_no_collapse = true, .window_no_saved_settings = true,
                    .window_no_bring_to_front = true, .window_no_inputs = true,
                    .window_padding_zero = true}, {piece.x, piece.y},
                    {piece.width, piece.height});
                if (!overlay.ContentVisible()) continue;
                std::vector<ui::UiCanvasPrimitive> marks{{
                    .kind = ui::UiCanvasPrimitiveKind::Rect,
                    .second = {1.0f, 1.0f}, .color = {1.0f, 0.68f, 0.08f, 1.0f},
                    .thickness = 2.0f}};
                (void)context.Canvas({.id = window_id + ".border", .label = label,
                    .semantic_role = ui::UiRole::Canvas},
                    {piece.width, piece.height}, std::move(marks));
            }
        };
        for (const std::string &region : highlighted_regions_)
        {
            const WorkspaceRect *const bounds = model_.RegionBounds(region);
            if (bounds == nullptr || bounds->IsEmpty()) continue;
            draw_outline(region, "Affected dock", *bounds, floating_bounds_);
        }
        for (const auto &[id, target] : highlighted_panels_)
        {
            std::vector<WorkspaceRect> blockers = floating_bounds_;
            std::erase(blockers, target);
            draw_outline(id, "Affected floating panel", target, blockers);
        }
    }

    void EditorWorkspace::RenderSplitters(ui::UiContext &context)
    {
        const ui::UiVec2 pointer = context.PointerPosition();
        const bool over_float = std::any_of(floating_bounds_.begin(), floating_bounds_.end(),
            [pointer](const WorkspaceRect &rect) { return rect.Contains(pointer.x, pointer.y); });
        for (const WorkspaceSplit &split : model_.Preset().splits)
        {
            const WorkspaceRect *parent = model_.SplitBounds(split.id);
            if (parent == nullptr || parent->IsEmpty()) continue;
            const bool horizontal = split.axis == WorkspaceAxis::Horizontal;
            const float seam = horizontal ? parent->x + parent->width * split.fraction
                                          : parent->y + parent->height * split.fraction;
            const WorkspaceRect handle = horizontal
                ? WorkspaceRect{seam - 4.0f, parent->y, 8.0f, parent->height}
                : WorkspaceRect{parent->x, seam - 4.0f, parent->width, 8.0f};
            const auto exposed = active_split_ == split.id
                ? std::vector<WorkspaceRect>{handle} : SubtractOcclusions(handle, floating_bounds_);
            const bool pointer_over_handle =
                (!over_float || active_split_ == split.id) &&
                handle.Contains(pointer.x, pointer.y);
            const std::string window_id = MakeId("split.window." + split.id);
            const bool disable_input = over_float && active_split_ != split.id;
            auto overlay = context.Window({.id = window_id, .label = "Splitter",
                .enabled = !disable_input, .fixed_geometry = true,
                .window_no_title_bar = true, .window_no_background = true,
                .window_no_border = true, .window_no_collapse = true,
                .window_no_saved_settings = true,
                .window_no_inputs = disable_input, .window_padding_zero = true},
                {handle.x, handle.y}, {handle.width, handle.height});
            if (!overlay.ContentVisible()) continue;
            const auto input = context.CanvasInteractive({.id = MakeId("split.handle." + split.id),
                .label = "Splitter", .description = "Drag to resize the adjacent regions",
                .enabled = !disable_input, .semantic_role = ui::UiRole::Splitter},
                {handle.width, handle.height},
                [horizontal, handle, &exposed, active = active_split_ == split.id,
                 pointer_over_handle]
                (const ui::UiCanvasResult &pointer_input)
                {
                    std::vector<ui::UiCanvasPrimitive> marks;
                    const bool highlighted = pointer_over_handle || pointer_input.dragging || active;
                    const ui::UiColor color = highlighted
                        ? ui::UiColor{1.0f, 0.66f, 0.18f, 1.0f}
                        : ui::UiColor{0.28f, 0.32f, 0.38f, 0.95f};
                    const float first = highlighted ? 0.25f : 0.42f;
                    const float second = highlighted ? 0.75f : 0.58f;
                    for (const WorkspaceRect &piece : exposed)
                        marks.push_back({.kind = ui::UiCanvasPrimitiveKind::FilledRect,
                            .first = horizontal
                                ? ui::UiVec2{first, (piece.y - handle.y) / handle.height}
                                : ui::UiVec2{(piece.x - handle.x) / handle.width, first},
                            .second = horizontal
                                ? ui::UiVec2{second, (piece.y - handle.y + piece.height) / handle.height}
                                : ui::UiVec2{(piece.x - handle.x + piece.width) / handle.width, second},
                            .color = color});
                    return marks;
                });
            if (pointer_over_handle || input.dragging)
                context.SetPointerCursor(horizontal ? ui::UiPointerCursor::ResizeHorizontal
                                                    : ui::UiPointerCursor::ResizeVertical);
            const float extent = horizontal ? parent->width : parent->height;
            if (input.pressed && active_split_.empty())
            {
                active_split_ = split.id;
                split_start_fraction_ = split.fraction;
            }
            if (active_split_ != split.id) continue;
            if (input.cancelled)
            {
                model_.SetSplitFraction(split.id, split_start_fraction_);
                active_split_.clear();
                continue;
            }
            if (input.dragging || input.released)
            {
                const float delta = horizontal ? input.pointer_delta.x : input.pointer_delta.y;
                if (extent > 0.0f)
                    model_.SetSplitFraction(split.id, split.fraction + delta / extent);
            }
            if (input.released) active_split_.clear();
        }
    }

    void EditorWorkspace::CommitActions()
    {
        for (const PendingAction &action : pending_actions_)
        {
            switch (action.kind)
            {
            case ActionKind::Close: ClosePanel(action.panel); break;
            case ActionKind::Float:
                if (model_.Float(action.panel))
                {
                    model_.FindPanel(action.panel)->floating_bounds = action.floating_bounds;
                    FocusPanel(action.panel);
                }
                break;
            case ActionKind::Move:
                if (model_.MoveToRegion(action.panel, action.region)) FocusPanel(action.panel);
                break;
            case ActionKind::Show: model_.SetOpen(action.panel, true); break;
            case ActionKind::Select: model_.Select(action.panel); break;
            case ActionKind::LockPanel: model_.SetPanelLocked(action.panel, action.locked); break;
            case ActionKind::LockRegion: model_.SetRegionLocked(action.region, action.locked); break;
            }
        }
        pending_actions_.clear();
    }
}
