#include "viewer_ui.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string_view>
#include <utility>

#include "editor/platform/editor_file_dialog.h"
#include "editor_ui/ui_backend.h"
#include "module/animation/viewer_state.h"
#include "viewer_style.h"

namespace kpengine::animation
{
    namespace
    {
        using namespace editor::ui;
        using Kind = UiCanvasPrimitiveKind;

        constexpr editor::EditorFileDialogFilter kFormats[] = {
            {"Skeletal models", "*.glb;*.gltf;*.fbx"},
            {"glTF 2.0", "*.glb;*.gltf"},
            {"FBX", "*.fbx"}};

        UiContext::WindowScope Panel(UiContext &ui, std::string_view id, std::string_view title,
                                     UiVec2 offset, UiVec2 extent, bool full_bleed = false)
        {
            const auto origin = ui.Viewport().logical_origin;
            return ui.Window({.id = id, .label = title, .fixed_geometry = true,
                              .window_no_title_bar = true, .window_no_border = true,
                              .window_no_saved_settings = true, .window_padding_zero = full_bleed},
                             {origin.x + offset.x, origin.y + offset.y}, extent);
        }

        std::string NodeName(const Node &node, int index)
        {
            return node.name.empty() ? "Node " + std::to_string(index) : node.name;
        }

        std::string Scalar(float value)
        {
            char text[36]{};
            std::snprintf(text, sizeof(text), "%.4g", value);
            return text;
        }

        void ShowPosition(UiContext &ui, const Matrix4f &local, const Matrix4f &global)
        {
            constexpr UiTableColumn columns[] = {{"Axis", 33}, {"Local"}, {"Model"}};
            ui.Table("animation.position", columns, 0, true, [&] {
                constexpr const char *axes[] = {"X", "Y", "Z"};
                for (int i = 0; i < 3; ++i)
                {
                    ui.TableRow();
                    ui.TableColumn();
                    ui.Text(axes[i], UiTextRole::Muted);
                    ui.TableColumn();
                    ui.Text(Scalar(local[i][3]));
                    ui.TableColumn();
                    ui.Text(Scalar(global[i][3]));
                }
            });
        }

        void DrawLegend(UiContext &ui)
        {
            const float width = std::max(1.F, ui.AvailableContent().x);
            const UiColor stops[] = {{0.16F, 0.26F, 0.58F}, style::palette.accent, style::amber};
            std::vector<UiCanvasPrimitive> legend;
            for (int i = 0; i < 3; ++i)
            {
                legend.push_back({.kind = Kind::FilledRect, .first = {i / 3.F, 0},
                                  .second = {(i + 1) / 3.F, .17F}, .color = stops[i]});
                legend.push_back({.kind = Kind::Text, .first = {i * .5F, .34F}, .color = style::palette.muted,
                                  .text = std::to_string(i * 50) + "%", .text_anchor = {i * .5F, 0}});
            }
            ui.Canvas({.id = "animation.weight.legend", .label = "Influence"}, {width, 32}, std::move(legend));
        }
    }

    void ViewerUI::Draw(UiContext &ui, ViewerState &state, UiImageId texture)
    {
        const auto [width, height] = ui.Viewport().logical_extent;
        if (width <= 1 || height <= 1) return;
        if (displayed_.lock() != state.model)
        {
            displayed_ = state.model;
            filter_.clear();
            import_path_ = state.path;
            scrubbing_ = orbiting_ = false;
            RefreshHierarchy(state);
        }

        const auto theme = ui.Theme(style::palette);
        const bool narrow = width < style::sidebar_breakpoint;
        const bool split = width >= 1010;
        const float header = 56 + (narrow ? 37 : 0) + (state.error.empty() ? 0 : 58);
        const float footer = 108 + (width < style::transport_breakpoint ? 37 : 0);
        const float middle = std::max(1.F, height - header - footer);
        const float left = narrow ? (show_sidebar_ ? width : 0) :
            std::clamp(std::floor(width * .19F), 232.F, 330.F);
        const float right = split ? std::clamp(std::floor(width * .215F), 250.F, 340.F) : 0;
        {
            auto panel = Panel(ui, "animation.toolbar", "Animation viewer", {}, {width, header});
            if (panel.ContentVisible()) DrawImport(ui, state);
        }
        if (left > 0)
        {
            auto panel = Panel(ui, "animation.tree", "Skeleton", {0, header}, {left, middle});
            if (panel.ContentVisible())
            {
                if (split) DrawHierarchy(ui, state);
                else if (auto bar = ui.TabBar({.id = "animation.tabs", .label = "Rig"}); bar.Visible())
                {
                    if (auto tab = ui.TabItem({.id = "animation.nodes", .label = "Skeleton"}); tab.ContentVisible())
                        DrawHierarchy(ui, state);
                    if (auto tab = ui.TabItem({.id = "animation.details", .label = "Inspector"}); tab.ContentVisible())
                        DrawInspector(ui, state);
                }
            }
        }
        if (left < width)
        {
            const UiVec2 size{width - left - right, middle};
            auto panel = Panel(ui, "animation.viewport", "Preview", {left, header}, size, true);
            if (panel.ContentVisible()) DrawPreview(ui, state, texture, size);
        }
        if (right > 0)
        {
            auto panel = Panel(ui, "animation.inspector", "Inspector", {width - right, header},
                               {right, middle});
            if (panel.ContentVisible()) DrawInspector(ui, state);
        }
        auto playback = Panel(ui, "animation.timeline", "Playback", {0, header + middle}, {width, footer});
        if (playback.ContentVisible()) DrawTimeline(ui, state);
    }

    void ViewerUI::DrawImport(UiContext &ui, ViewerState &state)
    {
        const float width = ui.AvailableContent().x;
        const bool narrow = ui.Viewport().logical_extent.x < style::sidebar_breakpoint;
        const bool brand = width > 840;
        const auto &color = style::palette;
        if (brand)
        {
            ui.Canvas({.id = "animation.title", .label = "Animation"}, {142, style::row},
                      {{.kind = Kind::Line, .first = {.04F, .74F}, .second = {.17F, .26F},
                        .color = color.accent, .thickness = 2},
                       {.kind = Kind::Circle, .first = {.04F, .74F}, .color = color.accent,
                        .thickness = 2, .radius = .14F},
                       {.kind = Kind::Circle, .first = {.17F, .26F}, .color = color.accent,
                        .thickness = 2, .radius = .14F},
                       {.kind = Kind::Text, .first = {.28F, .5F}, .color = color.text, .text = "ANIMATION",
                        .text_anchor = {0, .5F}, .text_scale = 1.09F}});
            ui.SameLine();
        }
        if (ui.Button({.id = "animation.browse", .label = "Open rig...", .enabled = !state.loading,
                       .disabled_reason = "Import in progress", .width = 98, .height = style::row,
                       .emphasized = true}).activated)
        {
            const auto files = editor::PickFiles({.title = "Open skeletal model", .filters = kFormats});
            if (!files.empty())
            {
                import_path_ = files.front();
                state.Open(import_path_);
            }
        }
        ui.SameLine();
        const float reserve = (brand ? 150.F : 0.F) + 208 + (narrow ? 0 : 232);
        const auto path = ui.TextInput({.id = "animation.source", .label = "Model path",
                                        .hint = "Path to .glb, .gltf or .fbx",
                                        .width = std::max(55.F, width - reserve),
                                        .show_label = false, .text_submit_on_enter = true}, import_path_);
        import_path_ = path.value;
        ui.SameLine();
        const bool loadable = !state.loading && !import_path_.empty();
        const auto action = state.loading ? "Loading..." :
                            state.model && state.path == import_path_ ? "Reimport" : "Import";
        const auto open = ui.Button({.id = "animation.import", .label = action, .enabled = loadable,
                                     .disabled_reason = state.loading ? "Import in progress" : "Enter a file path",
                                     .width = 91, .height = style::row});
        if (loadable && (path.activated || open.activated)) state.Open(import_path_);
        if (narrow && ui.Button({.id = "animation.sidebar", .label = show_sidebar_ ? "Preview" : "Rig",
                                 .width = 76, .height = style::row}).activated)
            show_sidebar_ = !show_sidebar_;
        ui.SameLine();
        const auto bones = ui.Checkbox({.id = "animation.bones", .label = "Skeleton"}, show_skeleton_);
        if (bones.changed) show_skeleton_ = bones.value;
        ui.SameLine();
        if (ui.Button({.id = "animation.reset", .label = "Reset view", .width = 100,
                       .height = style::row}).activated)
            state.ResetCamera();
        if (!state.error.empty())
        {
            ui.Text("Import failed", UiTextRole::Error);
            ui.WrappedText(state.error);
        }
    }

    void ViewerUI::RefreshHierarchy(const ViewerState &state)
    {
        visible_nodes_.clear();
        if (!state.model) return;
        const auto &model = *state.model;
        bone_by_node_.assign(model.nodes.size(), -1);
        parent_joint_.resize(model.nodes.size());
        depth_.resize(model.nodes.size());
        for (std::size_t i = 0; i < model.bones.size(); ++i)
            bone_by_node_[model.bones[i].node] = static_cast<int>(i);
        for (std::size_t i = 0; i < model.nodes.size(); ++i)
        {
            const Node &node = model.nodes[i];
            depth_[i] = node.parent < 0 ? 0 : depth_[node.parent] + 1;
            // Keep unweighted transform nodes in the tree but skip them in the overlay.
            parent_joint_[i] = node.parent < 0 || bone_by_node_[node.parent] >= 0
                                   ? node.parent : parent_joint_[node.parent];
            if (filter_.empty() || std::search(node.name.begin(), node.name.end(), filter_.begin(),
                filter_.end(), [](unsigned char a, unsigned char b) {
                    return std::tolower(a) == std::tolower(b);
                }) != node.name.end())
                visible_nodes_.push_back(static_cast<int>(i));
        }
    }

    void ViewerUI::SelectNode(ViewerState &state, int node) const
    {
        state.selected_node = node;
        if (state.weight_bone >= 0) state.weight_bone = bone_by_node_[node];
    }

    void ViewerUI::DrawPreview(UiContext &ui, ViewerState &state, UiImageId texture, UiVec2 extent)
    {
        if (extent.x < 1 || extent.y < 1) return;
        state.preview_width = extent.x;
        state.preview_height = extent.y;
        const auto &color = style::palette;
        ui.CanvasInteractive({.id = "animation.canvas", .label = "Skeletal mesh",
                              .description = "Drag to orbit, scroll to zoom or select a joint",
                              .semantic_actions = {UiActionKind::Select}},
                             extent, [&](const UiCanvasResult &input) {
            std::vector<UiCanvasPrimitive> out;
            if (!texture || !state.model)
            {
                out.push_back({.kind = Kind::FilledRect, .second = {1, 1}, .color = color.panel});
                const auto message = state.loading ? "Reading skeleton and clips..." :
                    state.model ? "Preparing preview..." : "Open a GLB, glTF or FBX rig";
                out.push_back({.kind = Kind::Text, .first = {.5F, .5F}, .color = color.text, .text = message,
                               .text_anchor = {.5F, .5F}});
                return out;
            }
            out.push_back({.kind = Kind::Image, .second = {1, 1}, .image = texture});
            const auto &nodes = state.model->nodes;
            const auto &points = state.projected_nodes;
            if (show_skeleton_ && points.size() == nodes.size())
            {
                out.reserve(state.model->bones.size() * 4 + 8);
                const float unit = 1.F / std::min(extent.x, extent.y);
                const auto visible = [](Vector2f p) {
                    return p.x_ >= 0 && p.x_ <= 1 && p.y_ >= 0 && p.y_ <= 1;
                };
                float nearest = 12 * 12;
                int hovered = -1;
                for (int i = 0; i < static_cast<int>(nodes.size()); ++i)
                {
                    if (bone_by_node_[i] < 0 && state.selected_node != i) continue;
                    if (!visible(points[i])) continue;
                    const UiVec2 pos{points[i].x_, points[i].y_};
                    const float dx = (pos.x - input.normalized_pointer.x) * extent.x;
                    const float dy = (pos.y - input.normalized_pointer.y) * extent.y;
                    if (input.hovered && dx * dx + dy * dy < nearest)
                    {
                        nearest = dx * dx + dy * dy;
                        hovered = i;
                    }
                    const bool selected = state.selected_node == i;
                    const auto tint = selected ? style::amber : color.accent;
                    const int parent = parent_joint_[i];
                    if (parent >= 0 && visible(points[parent]))
                    {
                        const UiVec2 start{points[parent].x_, points[parent].y_};
                        out.push_back({.kind = Kind::Line, .first = start, .second = pos,
                                       .color = style::ink, .thickness = 5});
                        out.push_back({.kind = Kind::Line, .first = start, .second = pos,
                                       .color = tint, .thickness = 2});
                    }
                    const float radius = (selected ? 6 : 3.5F) * unit;
                    out.push_back({.kind = Kind::Circle, .first = pos, .color = style::ink,
                                   .thickness = 5, .radius = radius});
                    out.push_back({.kind = Kind::Circle, .first = pos, .color = tint,
                                   .thickness = 2.5F, .radius = radius});
                }
                if (hovered >= 0)
                {
                    ui.SetPointerCursor(UiPointerCursor::Hand);
                    if (input.pressed) SelectNode(state, hovered);
                    out.push_back({.kind = Kind::Text, .first = {.035F, .045F}, .color = style::amber,
                                   .text = NodeName(nodes[hovered], hovered).substr(0, 256)});
                }
            }
            if (input.pressed)
            {
                initial_yaw_ = state.yaw;
                initial_pitch_ = state.pitch;
                orbiting_ = true;
            }
            if (orbiting_ && input.dragging && !input.pressed)
            {
                state.yaw -= input.pointer_delta.x * .007F;
                state.pitch = std::clamp(state.pitch + input.pointer_delta.y * .007F, -1.54F, 1.54F);
            }
            if (orbiting_ && input.cancelled)
            {
                state.yaw = initial_yaw_;
                state.pitch = initial_pitch_;
            }
            if (input.cancelled || input.released) orbiting_ = false;
            if (input.hovered && input.wheel_delta != 0)
                state.zoom = std::clamp(state.zoom * std::pow(1.14F, input.wheel_delta), .15F, 12.F);
            if (extent.x > 360 && extent.y > 150)
            {
                const auto hint = show_skeleton_ ? "Drag to orbit    /    Scroll to zoom    /    Click a joint" :
                                                  "Drag to orbit    /    Scroll to zoom";
                out.push_back({.kind = Kind::FilledRect, .first = {.5F - 176 / extent.x, 1 - 40 / extent.y},
                               .second = {.5F + 176 / extent.x, 1 - 12 / extent.y}, .color = style::ink, .radius = 6});
                out.push_back({.kind = Kind::Text, .first = {.5F, 1 - 26 / extent.y}, .color = color.muted,
                               .text = hint, .text_anchor = {.5F, .5F}, .text_scale = .91F});
            }
            return out;
        });
    }

    void ViewerUI::DrawHierarchy(UiContext &ui, ViewerState &state)
    {
        ui.Section("Skeleton");
        if (!state.model)
        {
            ui.Text(state.loading ? "Reading hierarchy..." : "No rig loaded", UiTextRole::Muted);
            return;
        }
        const auto &nodes = state.model->nodes;
        const auto search = ui.TextInput({.id = "animation.filter", .label = "Find node",
                                          .hint = "Find a bone or node", .width = ui.AvailableContent().x,
                                          .show_label = false}, filter_);
        if (search.changed)
        {
            filter_ = search.value;
            RefreshHierarchy(state);
        }
        if (visible_nodes_.empty())
        {
            ui.Text("No matching nodes", UiTextRole::Muted);
            return;
        }
        ui.Text(std::to_string(visible_nodes_.size()) + " nodes", UiTextRole::Muted);
        ui.SameLine();
        ui.Text("*  Bone", UiTextRole::Accent);
        constexpr float height = 20;
        ui.VirtualList("animation.hierarchy", visible_nodes_.size(), height + style::gap, false,
                       [&](UiListRange range) {
            for (auto i = range.first; i < range.last; ++i)
            {
                const auto index = visible_nodes_[i];
                const bool weighted = bone_by_node_[index] >= 0;
                const int indent = filter_.empty() ? std::min(depth_[index], 10) : 0;
                const auto label = std::string(indent * 2, ' ') + (weighted ? "*  " : "-  ") +
                                   NodeName(nodes[index], index);
                const auto item = ui.Selectable(
                    {.id = "animation.node." + std::to_string(index), .label = label, .height = height,
                     .text_role = weighted ? UiTextRole::Accent : UiTextRole::Primary},
                    state.selected_node == index);
                if (item.activated) SelectNode(state, index);
            }
        });
    }

    void ViewerUI::DrawInspector(UiContext &ui, ViewerState &state)
    {
        ui.Section("Inspector");
        if (!state.model) return;
        const auto &model = *state.model;
        const auto i = static_cast<std::size_t>(state.selected_node);
        if (i < model.nodes.size() && i < state.pose.locals.size() && i < state.pose.globals.size())
        {
            const auto &node = model.nodes[i];
            ui.WrappedText(NodeName(node, state.selected_node));
            if (node.parent >= 0)
            {
                ui.Text("Parent", UiTextRole::Muted);
                ui.WrappedText(NodeName(model.nodes[node.parent], node.parent));
            }
            const int bone = bone_by_node_[i];
            if (bone >= 0)
            {
                const auto heat = ui.Checkbox({.id = "animation.weights", .label = "Show bone weights"},
                                              state.weight_bone >= 0);
                if (heat.changed) state.weight_bone = heat.value ? bone : -1;
                if (state.weight_bone >= 0) DrawLegend(ui);
            }
            else ui.Text("Transform only", UiTextRole::Muted);
            ui.Section("Position");
            const Matrix4f &local = state.pose.locals[i];
            ShowPosition(ui, local, state.pose.globals[i]);
            ui.Section("Local basis");
            constexpr UiTableColumn axes[] = {{"X"}, {"Y"}, {"Z"}};
            ui.Table("animation.basis", axes, 0, true, [&] {
                for (int row = 0; row < 3; ++row)
                {
                    ui.TableRow();
                    for (int col = 0; col < 3; ++col)
                    {
                        ui.TableColumn();
                        ui.Text(Scalar(local[row][col]));
                    }
                }
            });
        }
        else ui.WrappedText("Select a node in the tree or a joint in the preview.");
        ui.Section("Model");
        ui.Text(std::to_string(model.vertices.size()) + " vertices");
        ui.Text(std::to_string(model.indices.size() / 3) + " triangles");
        ui.Text(std::to_string(model.materials.size()) + " materials");
        ui.Text(std::to_string(model.clips.size()) + " clips");
    }
}
