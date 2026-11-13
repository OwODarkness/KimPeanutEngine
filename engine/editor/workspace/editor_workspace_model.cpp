#include "editor_workspace_model.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace kpengine::editor
{
    namespace
    {
        float ClampFirst(const float desired, const float extent, const float min_first,
                         const float min_second)
        {
            const float total_min = min_first + min_second;
            if (extent <= total_min)
                return total_min > 0.0f ? extent * min_first / total_min : extent * 0.5f;
            return std::clamp(desired, min_first, extent - min_second);
        }
    }

    EditorWorkspaceModel::EditorWorkspaceModel(WorkspaceLayoutPreset preset)
        : preset_(std::move(preset)), region_bounds_(preset_.regions.size()),
          split_bounds_(preset_.splits.size())
    {
        for (std::size_t i = 0; i < preset_.regions.size(); ++i)
        {
            locked_by_region_.emplace(preset_.regions[i].id, false);
            if (preset_.regions[i].id.empty())
                throw std::invalid_argument("workspace region IDs must be nonempty and unique");
            for (std::size_t j = i + 1; j < preset_.regions.size(); ++j)
                if (preset_.regions[i].id == preset_.regions[j].id)
                    throw std::invalid_argument("workspace region IDs must be nonempty and unique");
        }
        if (preset_.root < 0 || static_cast<std::size_t>(preset_.root) >= preset_.splits.size())
            throw std::invalid_argument("workspace preset root split is invalid");
        std::unordered_set<std::string> split_ids;
        for (const WorkspaceSplit &split : preset_.splits)
            if (split.id.empty() || !split_ids.insert(split.id).second ||
                !std::isfinite(split.fraction))
                throw std::invalid_argument("workspace split IDs and fractions must be valid");

        std::vector<bool> visiting(preset_.splits.size());
        std::vector<bool> visited(preset_.splits.size());
        std::vector<bool> regions_seen(preset_.regions.size());
        const auto validate_node = [this, &visiting, &visited, &regions_seen](const auto &self,
                                                                             const int node) -> void
        {
            if (node >= 0)
            {
                const auto index = static_cast<std::size_t>(node);
                if (index >= preset_.splits.size() || visiting[index] || visited[index])
                    throw std::invalid_argument("workspace layout must be an acyclic tree");
                visiting[index] = true;
                const WorkspaceSplit &split = preset_.splits[index];
                self(self, split.first);
                self(self, split.second);
                visiting[index] = false;
                visited[index] = true;
                return;
            }
            if (node == 0)
                throw std::invalid_argument("workspace layout contains an invalid child");
            const std::size_t region = static_cast<std::size_t>(-node - 1);
            if (region >= regions_seen.size() || regions_seen[region])
                throw std::invalid_argument("workspace layout has an invalid or repeated region");
            regions_seen[region] = true;
        };
        validate_node(validate_node, preset_.root);
        if (std::find(visited.begin(), visited.end(), false) != visited.end() ||
            std::find(regions_seen.begin(), regions_seen.end(), false) != regions_seen.end())
            throw std::invalid_argument("workspace layout must place every split and region");
    }

    WorkspaceLayoutState EditorWorkspaceModel::CaptureLayoutState() const
    {
        WorkspaceLayoutState state;
        state.split_fractions.reserve(preset_.splits.size());
        for (const WorkspaceSplit &split : preset_.splits)
            state.split_fractions.emplace_back(split.id, split.fraction);

        state.panels.reserve(panels_.size());
        for (const WorkspacePanelState &panel : panels_)
            state.panels.push_back({panel.id, panel.region, panel.open,
                                    panel.floating_bounds, panel.locked});

        state.active_tabs.reserve(active_by_region_.size());
        for (const auto &[region, panel] : active_by_region_)
            state.active_tabs.emplace_back(region, panel);
        state.locked_regions.reserve(locked_by_region_.size());
        for (const auto &[region, locked] : locked_by_region_)
            state.locked_regions.emplace_back(region, locked);
        std::sort(state.locked_regions.begin(), state.locked_regions.end(),
            [](const auto &left, const auto &right) { return left.first < right.first; });
        return state;
    }

    bool EditorWorkspaceModel::ApplyLayoutState(const WorkspaceLayoutState &state)
    {
        if (state.version != 1) return false;
        for (const auto &[id, fraction] : state.split_fractions)
        {
            const auto split = std::find_if(preset_.splits.begin(), preset_.splits.end(),
                [&id](const WorkspaceSplit &candidate) { return candidate.id == id; });
            if (split != preset_.splits.end() && std::isfinite(fraction))
                split->fraction = std::clamp(fraction, 0.0f, 1.0f);
        }

        const auto known_region = [this](const std::string_view id)
        {
            return std::any_of(preset_.regions.begin(), preset_.regions.end(),
                [id](const WorkspaceRegion &region) { return region.id == id; });
        };
        std::vector<std::string> saved_order;
        saved_order.reserve(state.panels.size());
        for (const WorkspacePanelLayoutState &saved : state.panels)
        {
            WorkspacePanelState *const panel = FindPanel(saved.id);
            if (panel == nullptr) continue;
            if (saved.region && !known_region(*saved.region)) continue;
            panel->region = saved.region;
            panel->open = saved.open;
            panel->locked = saved.locked;
            if (!saved.floating_bounds.IsEmpty() &&
                std::isfinite(saved.floating_bounds.x) && std::isfinite(saved.floating_bounds.y) &&
                std::isfinite(saved.floating_bounds.width) &&
                std::isfinite(saved.floating_bounds.height))
                panel->floating_bounds = saved.floating_bounds;
            saved_order.push_back(panel->id);
        }

        for (auto &[region, locked] : locked_by_region_)
        {
            const auto saved = std::find_if(state.locked_regions.begin(), state.locked_regions.end(),
                [&region](const auto &entry) { return entry.first == region; });
            locked = saved != state.locked_regions.end() && saved->second;
        }

        std::unordered_map<std::string, std::size_t> order;
        for (std::size_t index = 0; index < saved_order.size(); ++index)
            order.try_emplace(saved_order[index], index);
        std::stable_sort(panels_.begin(), panels_.end(), [&order](const auto &left, const auto &right)
        {
            const auto left_order = order.find(left.id), right_order = order.find(right.id);
            if (left_order == order.end()) return false;
            if (right_order == order.end()) return true;
            return left_order->second < right_order->second;
        });

        active_by_region_.clear();
        for (const WorkspacePanelState &panel : panels_)
            if (panel.open && panel.region)
                active_by_region_.try_emplace(*panel.region, panel.id);
        for (const auto &[region, panel_id] : state.active_tabs)
        {
            const WorkspacePanelState *const panel = FindPanel(panel_id);
            if (known_region(region) && panel != nullptr && panel->open && panel->region == region)
                active_by_region_[region] = panel_id;
        }
        return true;
    }

    bool EditorWorkspaceModel::AddPanel(std::string id, std::string title,
                                        std::optional<std::string> region)
    {
        const bool known = !region || std::any_of(preset_.regions.begin(), preset_.regions.end(),
            [&region](const WorkspaceRegion &candidate) { return candidate.id == *region; });
        if (id.empty() || title.empty() || FindPanel(id) != nullptr || !known) return false;
        panels_.push_back({std::move(id), std::move(title), std::move(region), true});
        if (panels_.back().region)
            active_by_region_.try_emplace(*panels_.back().region, panels_.back().id);
        return true;
    }

    WorkspacePanelState *EditorWorkspaceModel::FindPanel(const std::string_view id) noexcept
    {
        const auto found = std::find_if(panels_.begin(), panels_.end(),
            [id](const WorkspacePanelState &panel) { return panel.id == id; });
        return found == panels_.end() ? nullptr : &*found;
    }

    const WorkspacePanelState *EditorWorkspaceModel::FindPanel(const std::string_view id) const noexcept
    {
        const auto found = std::find_if(panels_.begin(), panels_.end(),
            [id](const WorkspacePanelState &panel) { return panel.id == id; });
        return found == panels_.end() ? nullptr : &*found;
    }

    bool EditorWorkspaceModel::SetOpen(const std::string_view id, const bool open)
    {
        if (auto *panel = FindPanel(id))
        {
            panel->open = open;
            if (open && panel->region) active_by_region_[*panel->region] = panel->id;
            else if (panel->region && ActivePanel(*panel->region) == panel->id)
            {
                active_by_region_.erase(*panel->region);
                const auto replacement = std::find_if(panels_.begin(), panels_.end(),
                    [panel](const WorkspacePanelState &candidate)
                    {
                        return candidate.open && candidate.region == panel->region;
                    });
                if (replacement != panels_.end())
                    active_by_region_[*panel->region] = replacement->id;
            }
            return true;
        }
        return false;
    }

    bool EditorWorkspaceModel::IsLocked(const std::string_view id) const noexcept
    {
        const WorkspacePanelState *const panel = FindPanel(id);
        if (panel == nullptr) return false;
        return panel->region ? IsRegionLocked(*panel->region) : panel->locked;
    }

    bool EditorWorkspaceModel::SetPanelLocked(const std::string_view id,
                                              const bool locked) noexcept
    {
        WorkspacePanelState *const panel = FindPanel(id);
        if (panel == nullptr) return false;
        panel->locked = locked;
        return true;
    }

    bool EditorWorkspaceModel::IsRegionLocked(const std::string_view region) const noexcept
    {
        const auto found = std::find_if(locked_by_region_.begin(), locked_by_region_.end(),
            [region](const auto &entry) { return entry.first == region; });
        return found != locked_by_region_.end() && found->second;
    }

    bool EditorWorkspaceModel::SetRegionLocked(const std::string_view region,
                                                const bool locked) noexcept
    {
        const auto found = std::find_if(locked_by_region_.begin(), locked_by_region_.end(),
            [region](const auto &entry) { return entry.first == region; });
        if (found == locked_by_region_.end()) return false;
        found->second = locked;
        return true;
    }

    bool EditorWorkspaceModel::Select(const std::string_view id)
    {
        auto *panel = FindPanel(id);
        if (panel == nullptr || !panel->region || !panel->open) return false;
        active_by_region_[*panel->region] = panel->id;
        return true;
    }

    std::string_view EditorWorkspaceModel::ActivePanel(const std::string_view region) const noexcept
    {
        const auto found = std::find_if(active_by_region_.begin(), active_by_region_.end(),
            [region](const auto &entry) { return entry.first == region; });
        return found == active_by_region_.end() ? std::string_view{} : found->second;
    }

    bool EditorWorkspaceModel::MoveToRegion(const std::string_view id, std::string region)
    {
        const bool known = std::any_of(preset_.regions.begin(), preset_.regions.end(),
            [&region](const WorkspaceRegion &candidate) { return candidate.id == region; });
        auto *panel = FindPanel(id);
        if (!known || panel == nullptr || IsLocked(id) || IsRegionLocked(region)) return false;
        if (panel->region)
        {
            const WorkspaceRect *old_bounds = RegionBounds(*panel->region);
            if (old_bounds != nullptr) panel->floating_bounds = *old_bounds;
            const auto active = active_by_region_.find(*panel->region);
            if (active != active_by_region_.end() && active->second == panel->id)
            {
                active_by_region_.erase(active);
                const auto replacement = std::find_if(panels_.begin(), panels_.end(),
                    [panel](const WorkspacePanelState &candidate)
                    {
                        return candidate.id != panel->id && candidate.open &&
                               candidate.region == panel->region;
                    });
                if (replacement != panels_.end()) active_by_region_[*panel->region] = replacement->id;
            }
        }
        panel->region = std::move(region);
        panel->open = true;
        active_by_region_[*panel->region] = panel->id;
        const auto panel_position = std::find_if(panels_.begin(), panels_.end(),
            [panel](const WorkspacePanelState &candidate) { return &candidate == panel; });
        if (panel_position != panels_.end() && std::next(panel_position) != panels_.end())
            std::rotate(panel_position, std::next(panel_position), panels_.end());
        return true;
    }

    bool EditorWorkspaceModel::Float(const std::string_view id)
    {
        auto *panel = FindPanel(id);
        if (panel == nullptr || IsLocked(id)) return false;
        if (panel->region)
        {
            const WorkspaceRect *bounds = RegionBounds(*panel->region);
            if (bounds != nullptr) panel->floating_bounds = *bounds;
            const auto active = active_by_region_.find(*panel->region);
            if (active != active_by_region_.end() && active->second == panel->id)
            {
                active_by_region_.erase(active);
                const auto replacement = std::find_if(panels_.begin(), panels_.end(),
                    [panel](const WorkspacePanelState &candidate)
                    {
                        return candidate.id != panel->id && candidate.open &&
                               candidate.region == panel->region;
                    });
                if (replacement != panels_.end()) active_by_region_[*panel->region] = replacement->id;
            }
        }
        panel->region.reset();
        panel->open = true;
        return true;
    }

    void EditorWorkspaceModel::Resolve(const WorkspaceRect &bounds)
    {
        std::fill(region_bounds_.begin(), region_bounds_.end(), WorkspaceRect{});
        std::fill(split_bounds_.begin(), split_bounds_.end(), WorkspaceRect{});
        ResolveNode(preset_.root, bounds);
    }

    float EditorWorkspaceModel::MinimumExtent(const int child, const WorkspaceAxis axis) const noexcept
    {
        if (child < 0 || static_cast<std::size_t>(child) >= preset_.splits.size()) return 0.0f;
        const WorkspaceSplit &split = preset_.splits[static_cast<std::size_t>(child)];
        const float first = MinimumExtent(split.first, axis);
        const float second = MinimumExtent(split.second, axis);
        if (split.axis == axis)
            return std::max(split.minimum_first, first) + std::max(split.minimum_second, second);
        return std::max(first, second);
    }

    void EditorWorkspaceModel::ResolveNode(const int node, const WorkspaceRect &bounds)
    {
        if (node < 0 || static_cast<std::size_t>(node) >= preset_.splits.size()) return;
        const WorkspaceSplit &split = preset_.splits[static_cast<std::size_t>(node)];
        split_bounds_[static_cast<std::size_t>(node)] = bounds;
        const bool horizontal = split.axis == WorkspaceAxis::Horizontal;
        const float extent = horizontal ? bounds.width : bounds.height;
        const float minimum_first = std::max(split.minimum_first, MinimumExtent(split.first, split.axis));
        const float minimum_second = std::max(split.minimum_second, MinimumExtent(split.second, split.axis));
        const float first_extent = ClampFirst(extent * split.fraction, extent,
                                              minimum_first, minimum_second);
        WorkspaceRect first = bounds, second = bounds;
        if (horizontal)
        {
            first.width = first_extent;
            second.x += first_extent;
            second.width -= first_extent;
        }
        else
        {
            first.height = first_extent;
            second.y += first_extent;
            second.height -= first_extent;
        }
        const auto resolve_child = [this](const int child, const WorkspaceRect &rect)
        {
            if (child >= 0) ResolveNode(child, rect);
            else
            {
                const std::size_t region = static_cast<std::size_t>(-child - 1);
                if (region < region_bounds_.size()) region_bounds_[region] = rect;
            }
        };
        resolve_child(split.first, first);
        resolve_child(split.second, second);
    }

    const WorkspaceRect *EditorWorkspaceModel::RegionBounds(const std::string_view id) const noexcept
    {
        const auto found = std::find_if(preset_.regions.begin(), preset_.regions.end(),
            [id](const WorkspaceRegion &region) { return region.id == id; });
        return found == preset_.regions.end() ? nullptr :
            &region_bounds_[static_cast<std::size_t>(found - preset_.regions.begin())];
    }

    const WorkspaceRect *EditorWorkspaceModel::SplitBounds(const std::string_view id) const noexcept
    {
        const auto found = std::find_if(preset_.splits.begin(), preset_.splits.end(),
            [id](const WorkspaceSplit &split) { return split.id == id; });
        return found == preset_.splits.end() ? nullptr :
            &split_bounds_[static_cast<std::size_t>(found - preset_.splits.begin())];
    }

    std::pair<float, float> EditorWorkspaceModel::SplitFractionRange(
        const std::string_view id) const noexcept
    {
        const auto found = std::find_if(preset_.splits.begin(), preset_.splits.end(),
            [id](const WorkspaceSplit &split) { return split.id == id; });
        if (found == preset_.splits.end()) return {0.0f, 1.0f};
        const std::size_t index = static_cast<std::size_t>(found - preset_.splits.begin());
        const WorkspaceRect &bounds = split_bounds_[index];
        const float extent = found->axis == WorkspaceAxis::Horizontal ? bounds.width : bounds.height;
        const float minimum_first = std::max(found->minimum_first, MinimumExtent(found->first, found->axis));
        const float minimum_second = std::max(found->minimum_second, MinimumExtent(found->second, found->axis));
        if (extent <= 0.0f) return {0.0f, 1.0f};
        if (extent <= minimum_first + minimum_second)
        {
            const float fixed = minimum_first + minimum_second > 0.0f
                ? minimum_first / (minimum_first + minimum_second) : 0.5f;
            return {fixed, fixed};
        }
        return {minimum_first / extent, 1.0f - minimum_second / extent};
    }

    bool EditorWorkspaceModel::SetSplitFraction(const std::string_view id,
                                                const float fraction) noexcept
    {
        const auto found = std::find_if(preset_.splits.begin(), preset_.splits.end(),
            [id](const WorkspaceSplit &split) { return split.id == id; });
        if (found == preset_.splits.end() || !std::isfinite(fraction)) return false;
        const auto [minimum, maximum] = SplitFractionRange(id);
        found->fraction = std::clamp(fraction, minimum, maximum);
        return true;
    }
}
