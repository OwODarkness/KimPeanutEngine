#include "asset_reference_view.h"

#include <string>
#include <utility>
#include <vector>

#include "editor_ui/ui_backend.h"

namespace kpengine::editor
{
    namespace
    {
        const char *DirectionLabel(const AssetReferenceDirection direction)
        {
            return direction == AssetReferenceDirection::Dependencies ? "Dependencies" : "Referencers";
        }
        const char *PresentationLabel(const AssetReferencePresentation presentation)
        {
            return presentation == AssetReferencePresentation::Tree ? "Hierarchy" : "Text";
        }
        std::string RowTitle(const AssetReferenceRow &row)
        {
            if (row.type_name.empty()) return row.display_name;
            return row.type_name + "  " + row.display_name;
        }
        std::string IndentedRow(const AssetReferenceRow &row)
        {
            std::string text(static_cast<std::size_t>(row.depth) * 2, ' ');
            switch (row.kind)
            {
            case AssetReferenceRowKind::Root: text += "[root] "; break;
            case AssetReferenceRowKind::Edge: text += "[asset] "; break;
            case AssetReferenceRowKind::SharedLeaf: text += "[shared] "; break;
            case AssetReferenceRowKind::CycleLeaf: text += "[cycle] "; break;
            case AssetReferenceRowKind::MissingLeaf: text += "[missing] "; break;
            case AssetReferenceRowKind::UnknownCoverageLeaf: text += "[unknown] "; break;
            case AssetReferenceRowKind::Truncation: text += "[truncated] "; break;
            }
            text += RowTitle(row);
            if (!row.state_label.empty()) text += "  |  " + row.state_label;
            if (!row.relation_label.empty()) text += "  |  " + row.relation_label;
            if (!row.annotation.empty()) text += "  |  " + row.annotation;
            return text;
        }
    }

    void AssetReferenceView::Update(const bool visible)
    {
        if (visible)
            model_.Sync();
    }

    void AssetReferenceView::Draw(ui::UiContext &context)
    {
        std::vector<ui::UiChoice> directions;
        for (const AssetReferenceDirection direction : {AssetReferenceDirection::Dependencies,
                                                         AssetReferenceDirection::Referencers})
            directions.push_back({DirectionLabel(direction), DirectionLabel(direction),
                                  ui::UiValue{DirectionLabel(direction)}});
        const auto direction = context.Combo<std::string>(
            {.id = "asset.references.direction", .label = "Direction"},
            DirectionLabel(model_.Direction()), std::move(directions));
        if (direction.changed)
        {
            model_.SetDirection(direction.value == "Dependencies"
                ? AssetReferenceDirection::Dependencies : AssetReferenceDirection::Referencers);
            copied_ = false;
        }

        std::vector<ui::UiChoice> presentations;
        presentations.push_back({"hierarchy", "Hierarchy", ui::UiValue{std::string{"hierarchy"}}});
        presentations.push_back({"text", "Text", ui::UiValue{std::string{"text"}}});
        const auto presentation = context.Combo<std::string>(
            {.id = "asset.references.presentation", .label = "Presentation"},
            model_.Presentation() == AssetReferencePresentation::Tree ? "hierarchy" : "text",
            std::move(presentations));
        if (presentation.changed)
        {
            model_.SetPresentation(presentation.value == "hierarchy"
                ? AssetReferencePresentation::Tree : AssetReferencePresentation::Text);
            copied_ = false;
        }

        if (context.Button({.id = "asset.references.expand_all", .label = "Expand all"}).activated)
            model_.ExpandAll();
        if (context.Button({.id = "asset.references.collapse_all", .label = "Collapse all"}).activated)
            model_.CollapseAll();
        if (context.Button({.id = "asset.references.copy", .label = "Copy",
                .enabled = model_.HasResolvedRoot(),
                .disabled_reason = "The selected root is not present in the current catalog"}).activated)
        {
            context.SetClipboardText(model_.ExportedText());
            copied_ = true;
        }
        if (copied_) context.Text("Copied", ui::UiTextRole::Success);
        context.Text("Root: " + (model_.RootKey().empty() ? std::string{"<none>"} : model_.RootKey()),
                     ui::UiTextRole::Muted);
        if (locate_in_browser_ && model_.HasResolvedRoot() &&
            context.Button({.id = "asset.references.locate", .label = "Locate in Browser"}).activated)
            locate_in_browser_(model_.RootKey());

        if (model_.RootKey().empty())
        {
            context.Text("Select an asset in Asset Browser and open its references.",
                         ui::UiTextRole::Muted);
            return;
        }
        if (!model_.RootDiagnostic().empty())
            context.Text(model_.RootDiagnostic(), ui::UiTextRole::Warning);

        if (model_.Presentation() == AssetReferencePresentation::Text)
            context.WrappedText(model_.ExportedText());
        else
        {
            const std::vector<AssetReferenceRow> rows = model_.Rows();
            context.VirtualList("asset.references.rows", rows.size(), 34.0F, false,
                [this, &context, &rows](const ui::UiListRange range)
                {
                    for (std::size_t index = range.first; index < range.last; ++index)
                    {
                        const AssetReferenceRow &row = rows[index];
                        if (row.has_children)
                        {
                            const std::string expand_id = "asset.references.expand." + row.occurrence_key;
                            const std::string label = row.expanded ? "-" : "+";
                            ui::UiControlDescriptor expand_control{};
                            expand_control.id = expand_id;
                            expand_control.label = label;
                            expand_control.description = row.expanded
                                ? "Collapse children" : "Expand children";
                            if (context.Button(expand_control).activated)
                                model_.ToggleExpanded(row.occurrence_key);
                            context.SameLine();
                        }
                        const std::string id = "asset.references.row." + row.occurrence_key;
                        const std::string label = IndentedRow(row);
                        ui::UiControlDescriptor row_control{};
                        row_control.id = id;
                        row_control.label = label;
                        std::string description = "Asset key: " + row.stable_key;
                        if (!row.annotation.empty())
                            description += "\n" + row.annotation;
                        row_control.description = description;
                        if (context.Selectable(row_control,
                                row.occurrence_key == model_.SelectedOccurrence()).activated)
                        {
                            model_.SelectOccurrence(row.occurrence_key);
                            copied_ = false;
                        }
                    }
                });
        }
        DrawDetails(context);
        const AssetReferenceRow *selected = model_.SelectedRow();
        if (selected != nullptr && selected->kind == AssetReferenceRowKind::Edge &&
            context.Button({.id = "asset.references.use_as_root", .label = "Use as root"}).activated)
        {
            model_.SetRoot(selected->stable_key);
            copied_ = false;
        }
    }

    void AssetReferenceView::DrawDetails(ui::UiContext &context)
    {
        const AssetReferenceRow *row = model_.SelectedRow();
        if (row == nullptr) return;
        context.Section("REFERENCE DETAILS");
        context.Text(RowTitle(*row) + "  |  " + row->state_label);
        if (!row->relation_token.empty()) context.Text("Relation: " + row->relation_token, ui::UiTextRole::Muted);
        if (!row->logical_path.empty()) context.Text("Logical path: " + row->logical_path, ui::UiTextRole::Muted);
        if (!row->product_path.empty()) context.Text("Product path: " + row->product_path, ui::UiTextRole::Muted);
        if (!row->stable_key.empty()) context.Text("Stable key: " + row->stable_key, ui::UiTextRole::Muted);
        if (!row->annotation.empty()) context.Text(row->annotation, ui::UiTextRole::Warning);
    }
}
