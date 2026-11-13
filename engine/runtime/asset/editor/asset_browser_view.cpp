#include "asset_browser_view.h"

#include <algorithm>
#include <array>
#include <string>
#include <utility>
#include <vector>

#include "editor_ui/ui_backend.h"

namespace kpengine::editor
{
    namespace
    {
        const char *LocationLabel(const AssetBrowserLocation location)
        {
            switch (location)
            {
            case AssetBrowserLocation::All: return "All assets";
            case AssetBrowserLocation::ArchiveProducts: return "Archive products";
            case AssetBrowserLocation::RuntimeOnly: return "Runtime only";
            case AssetBrowserLocation::Missing: return "Missing";
            }
            return "All assets";
        }

        ui::UiChoice Choice(std::string key, std::string label)
        {
            return {key, std::move(label), ui::UiValue{key}};
        }
    }

    void AssetBrowserView::Update(const bool visible)
    {
        if (!visible || initial_refresh_attempted_)
            return;

        initial_refresh_attempted_ = true;
        if (!model_.Query().logical_prefix.empty())
            model_.SetLogicalPrefix({});
        if (model_.IsSourceAvailable() && (!model_.HasSnapshot() || model_.NodeCount() == 0))
            (void)model_.Refresh();
    }

    void AssetBrowserView::Draw(ui::UiContext &context)
    {
        if (!model_.IsSourceAvailable() && !model_.HasSnapshot())
        {
            context.Text(model_.Diagnostic().empty() ? "Asset catalog unavailable"
                                                      : model_.Diagnostic(),
                         ui::UiTextRole::Warning);
            return;
        }

        DrawToolbar(context);
        DrawFolders(context);
        DrawRows(context);
        DrawDetails(context);
        context.Text(std::to_string(model_.Rows().size()) + " shown / " +
                     std::to_string(model_.NodeCount()) + " assets | revision " +
                     std::to_string(model_.Revision()), ui::UiTextRole::Muted);
        if (model_.SnapshotWasPartial())
            context.Text("Partial catalog: " + std::to_string(model_.WarningCount()) +
                         " warning(s)", ui::UiTextRole::Warning);
        if (!model_.Diagnostic().empty())
            context.Text(model_.Diagnostic(), ui::UiTextRole::Warning);
    }

    void AssetBrowserView::DrawToolbar(ui::UiContext &context)
    {
        const AssetBrowserQuery query = model_.Query();
        std::vector<ui::UiChoice> locations;
        for (const AssetBrowserLocation value : {AssetBrowserLocation::All,
                 AssetBrowserLocation::ArchiveProducts, AssetBrowserLocation::RuntimeOnly,
                 AssetBrowserLocation::Missing})
            locations.push_back(Choice(std::to_string(static_cast<unsigned>(value)),
                                       LocationLabel(value)));
        const std::string location_key = std::to_string(static_cast<unsigned>(query.location));
        const auto location = context.Combo<std::string>(
            {.id = "asset.location", .label = "Location"}, location_key, std::move(locations));
        if (location.changed)
            model_.SetLocation(static_cast<AssetBrowserLocation>(std::stoi(location.value)));

        const auto search = context.TextInput(
            {.id = "asset.search", .label = "Search", .hint = "Search names, types, paths and aliases"},
            query.search);
        if (search.changed) model_.SetSearch(search.value);

        std::vector<ui::UiChoice> presentations;
        presentations.push_back(Choice("table", "Table"));
        presentations.push_back(Choice("tiles", "Compact list"));
        const std::string presentation = model_.Presentation() == AssetBrowserPresentation::Table
            ? "table" : "tiles";
        const auto view = context.Combo<std::string>(
            {.id = "asset.presentation", .label = "View"}, presentation,
            std::move(presentations));
        if (view.changed)
            model_.SetPresentation(view.value == "table" ? AssetBrowserPresentation::Table
                                                          : AssetBrowserPresentation::CompactTiles);

        std::vector<std::string> included = query.included_type_names;
        const auto all_types = context.Checkbox({.id = "asset.types.all", .label = "All types"},
                                                 included.empty());
        if (all_types.changed && all_types.value) model_.SetTypeFilter({});
        if (!model_.TypeNames().empty()) context.Section("TYPE FILTERS");
        for (const std::string &type : model_.TypeNames())
        {
            const bool selected = std::find(included.begin(), included.end(), type) != included.end();
            const auto edit = context.Checkbox({.id = "asset.type." + type, .label = type}, selected);
            if (!edit.changed) continue;
            if (edit.value) included.push_back(type);
            else std::erase(included, type);
            model_.SetTypeFilter(std::move(included));
            included = model_.Query().included_type_names;
        }
        if (context.Button({.id = "asset.refresh", .label = "Refresh"}).activated)
            (void)model_.Refresh();
        if (open_references_ && model_.SelectedRow() != nullptr &&
            context.Button({.id = "asset.open_references", .label = "Open References"}).activated)
            open_references_(model_.SelectedRow()->stable_key);
    }

    void AssetBrowserView::DrawFolders(ui::UiContext &context)
    {
        if (model_.Folders().empty()) return;
        std::vector<ui::UiChoice> choices;
        choices.push_back(Choice("", "All assets"));
        for (const AssetBrowserFolder &folder : model_.Folders())
            choices.push_back(Choice(folder.path, folder.path + " (" +
                std::to_string(folder.count) + ")"));
        const auto selected = context.Combo<std::string>(
            {.id = "asset.folder", .label = "Folder"}, model_.Query().logical_prefix,
            std::move(choices));
        if (selected.changed) model_.SetLogicalPrefix(selected.value);
    }

    void AssetBrowserView::DrawRows(ui::UiContext &context)
    {
        const std::array<ui::UiTableColumn, 5> columns{{
            {"Name", 240.0F}, {"Type", 110.0F}, {"State", 90.0F},
            {"Size", 90.0F}, {"Path", 0.0F}}};
        const float table_height = std::max(120.0F, context.AvailableContent().y - 150.0F);
        context.Table("asset.rows", columns, table_height, true, [&]
        {
            context.VirtualList("asset.rows.visible", model_.Rows().size(), 24.0F, false,
                [this, &context](const ui::UiListRange range)
                {
                    const auto &rows = model_.Rows();
                    for (std::size_t index = range.first; index < range.last; ++index)
                    {
                        const AssetBrowserRow &row = rows[index];
                        context.TableRow("asset.row." + row.stable_key,
                                          row.stable_key == model_.SelectedKey(), row.display_name);
                        context.TableColumn();
                        const std::string control_id = "asset.select." + row.stable_key;
                        ui::UiControlDescriptor descriptor{};
                        descriptor.id = control_id;
                        descriptor.label = row.display_name;
                        std::string description = "Asset key: " + row.stable_key;
                        if (!row.logical_path.empty())
                            description += "\n" + row.logical_path;
                        descriptor.description = description;
                        if (context.Selectable(descriptor,
                                row.stable_key == model_.SelectedKey()).activated)
                            model_.Select(row.stable_key);
                        context.TableColumn(); context.Text(row.type_name);
                        context.TableColumn(); context.Text(row.state_label);
                        context.TableColumn(); context.Text(row.size_label);
                        context.TableColumn(); context.Text(row.logical_path.empty() ? "-" : row.logical_path);
                    }
                });
        });
    }

    void AssetBrowserView::DrawDetails(ui::UiContext &context)
    {
        const AssetBrowserRow *row = model_.SelectedRow();
        if (row == nullptr)
        {
            context.Text("Select an asset to see its details", ui::UiTextRole::Muted);
            return;
        }
        context.Section("ASSET DETAILS");
        context.Text(row->display_name + "  |  " + row->type_name + "  |  " + row->state_label);
        if (!row->logical_path.empty()) context.Text("Logical path: " + row->logical_path, ui::UiTextRole::Muted);
        if (!row->product_path.empty()) context.Text("Product path: " + row->product_path, ui::UiTextRole::Muted);
        const AssetBrowserDetails details = model_.SelectedDetails();
        for (const std::string &alias : details.aliases) context.Text("Alias: " + alias, ui::UiTextRole::Muted);
        for (const std::string &source : details.source_paths) context.Text("Source: " + source, ui::UiTextRole::Muted);
        if (row->kind == asset::AssetCatalogNodeKind::MissingReference)
            context.Text("Authored reference has no asset behind it", ui::UiTextRole::Warning);
    }
}
