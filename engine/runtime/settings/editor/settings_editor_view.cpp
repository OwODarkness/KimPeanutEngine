#include "settings_editor_view.h"
#include "settings_property_fields_view.h"
#include "editor_ui/ui_backend.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <type_traits>
#include <unordered_set>

namespace kpengine::editor
{
    namespace
    {
        const char *EditStateLabel(const EditorSettingsEditState state)
        {
            switch (state)
            {
            case EditorSettingsEditState::Clean: return "Up to date";
            case EditorSettingsEditState::Dirty: return "Draft changes";
            case EditorSettingsEditState::Pending: return "Applying at next safe frame…";
            case EditorSettingsEditState::Applied: return "Applied";
            case EditorSettingsEditState::RestartRequired: return "Accepted for next launch";
            case EditorSettingsEditState::Rejected: return "Apply failed";
            case EditorSettingsEditState::Conflict: return "Settings changed elsewhere";
            case EditorSettingsEditState::Unavailable: return "Live settings unavailable";
            }
            return "Unknown state";
        }

        bool ScopeAllowed(const settings::SettingsEditorSection &section,
                          const settings::SettingSaveScope scope)
        {
            return std::find(section.allowed_save_scopes.begin(),
                             section.allowed_save_scopes.end(), scope) !=
                   section.allowed_save_scopes.end();
        }

        bool DraftHasChanges(const EditorSettingsDraft &draft)
        {
            for (const auto &[key, value] : draft.values)
            {
                const auto base = draft.base_values.find(key);
                if (base == draft.base_values.end() || base->second != value)
                    return true;
            }
            return false;
        }

        using ColorChannels = std::array<const settings::SettingPropertyDefinition *, 4>;

        std::optional<ColorChannels> FindColorChannels(
            const settings::SettingsEditorSection &section, const std::string_view category)
        {
            constexpr std::array<std::string_view, 4> suffixes{
                "_red", "_green", "_blue", "_alpha"};
            ColorChannels channels{};
            for (const settings::SettingPropertyDefinition &property : section.properties)
            {
                if (property.metadata.semantic != reflection::ReflectionWidgetSemantic::Color ||
                    property.metadata.category != category)
                    continue;
                for (std::size_t index = 0; index < suffixes.size(); ++index)
                    if (property.key.ends_with(suffixes[index]))
                        channels[index] = &property;
            }
            if (std::any_of(channels.begin(), channels.end(),
                            [](const auto *property) { return property == nullptr; }))
                return std::nullopt;
            return channels;
        }

        std::optional<ui::UiColor> ReadColor(
            const ColorChannels &channels, const EditorSettingsDraft &draft)
        {
            std::array<float, 4> values{};
            for (std::size_t index = 0; index < channels.size(); ++index)
            {
                const auto found = draft.values.find(channels[index]->key);
                if (found == draft.values.end())
                    return std::nullopt;
                const double *const value = found->second.TryGet<double>();
                if (value == nullptr || !std::isfinite(*value) || *value < 0.0 || *value > 1.0)
                    return std::nullopt;
                values[index] = static_cast<float>(*value);
            }
            return ui::UiColor{values[0], values[1], values[2], values[3]};
        }

        bool SavePending(const SettingsEditorModel &model)
        {
            return model.LastSaveResult().has_value() &&
                   model.LastSaveResult()->status ==
                       settings::SettingsSaveRequestStatus::Pending;
        }
    }

    SettingsEditorView::SettingsEditorView(
        SettingsEditorModel &model, settings::ISettingsEditorAccess *access)
        : model_(model), access_(access)
    {
    }

    void SettingsEditorView::BeforeWindowRender()
    {
        if (access_ != nullptr)
            model_.Refresh(*access_);
    }

    bool SettingsEditorView::BeginCloseRequest(const bool has_drafts,
                                               const bool has_pending)
    {
        close_cancelled_ = false;
        if (has_pending)
        {
            close_after_apply_ = true;
            close_retry_pending_ = true;
            return false;
        }
        if (has_drafts)
        {
            close_confirmation_requested_ = true;
            return false;
        }
        return true;
    }

    std::optional<bool> SettingsEditorView::PollCloseRequest(const bool has_drafts,
                                                              const bool has_pending)
    {
        if (close_requested_)
        {
            close_requested_ = false;
            return true;
        }
        if (close_cancelled_)
        {
            close_cancelled_ = false;
            return false;
        }
        if (close_after_apply_ && !has_drafts && !has_pending)
        {
            close_after_apply_ = false;
            close_retry_pending_ = false;
            return true;
        }
        if (close_after_apply_ && close_retry_pending_ && !has_pending)
        {
            close_after_apply_ = false;
            close_retry_pending_ = false;
            close_confirmation_requested_ = has_drafts;
        }
        return std::nullopt;
    }

    void SettingsEditorView::RenderContent(ui::UiContext &context)
    {
        if (access_ == nullptr)
        {
            context.WrappedText(
                "Settings are unavailable because Runtime did not publish the settings interface.");
            return;
        }

        const settings::SettingsEditorSnapshot &snapshot = model_.Snapshot();
        RenderCloseConfirmation(context);
        context.Text("Changes are drafts until you apply them. Saving is a separate action.",
                     ui::UiTextRole::Muted);
        if (snapshot.sections.empty())
        {
            context.WrappedText("No settings sections are registered.");
            return;
        }

        const ui::UiVec2 available = context.AvailableContent();
        constexpr float reserved_height = 96.0F;
        const float layout_height = std::max(120.0F, available.y - reserved_height);
        constexpr ui::UiTableColumn columns[] = {
            {"Settings", 230.0F}, {"Details", 0.0F}};
        const settings::SettingsEditorSection *selected_section = nullptr;
        context.Table("settings.layout", columns, layout_height, false,
                      [this, &context, &snapshot, &selected_section]
        {
            context.TableRow();
            context.TableColumn();
            RenderNavigation(context, snapshot);
            context.TableColumn();

            const auto selected = std::find_if(
                snapshot.sections.begin(), snapshot.sections.end(),
                [this](const settings::SettingsEditorSection &section)
                {
                    return section.key == model_.SelectedSection();
                });
            selected_section = selected != snapshot.sections.end() &&
                                       model_.MatchesSearch(*selected)
                                   ? &*selected : nullptr;
            if (selected_section == nullptr)
                context.WrappedText(model_.Search().empty()
                    ? "Choose a settings section from the list."
                    : "No settings match this search.");
            else
                RenderSection(context, snapshot, *selected_section);
        }, "Settings sections and details");
        if (selected_section != nullptr)
        {
            if (EditorSettingsDraft *const draft = model_.Draft(selected_section->key))
                RenderActions(context, *selected_section, snapshot, *draft);
        }
    }

    void SettingsEditorView::RenderNavigation(
        ui::UiContext &context, const settings::SettingsEditorSnapshot &snapshot)
    {
        const auto search = context.TextInput(
            {.id = "settings.search", .label = "Search", .hint = "Filter settings…"},
            model_.Search());
        if (search.changed)
            model_.SetSearch(search.value);
        if (!model_.Search().empty())
        {
            if (context.Button({.id = "settings.search.clear", .label = "Clear"}).activated)
                model_.SetSearch({});
        }

        std::size_t matching_sections = 0;
        for (const settings::SettingsEditorSection &section : snapshot.sections)
        {
            if (!model_.MatchesSearch(section))
                continue;
            ++matching_sections;
        }
        if (matching_sections == 0)
        {
            context.Text("No matching settings sections.", ui::UiTextRole::Muted);
            return;
        }

        const bool selection_visible = std::any_of(snapshot.sections.begin(), snapshot.sections.end(),
            [this](const settings::SettingsEditorSection &section)
            {
                return section.key == model_.SelectedSection() && model_.MatchesSearch(section);
            });
        if (!selection_visible)
        {
            const auto first = std::find_if(snapshot.sections.begin(), snapshot.sections.end(),
                [this](const settings::SettingsEditorSection &section)
                {
                    return model_.MatchesSearch(section);
                });
            if (first != snapshot.sections.end())
                model_.SelectSection(first->key);
        }

        context.Section("SETTINGS");
        for (const settings::SettingsEditorSection &section : snapshot.sections)
        {
            if (!model_.MatchesSearch(section))
                continue;
            const std::string label = section.category.empty()
                ? section.label : section.category + " / " + section.label;
            if (context.Selectable({.id = "settings.section." + section.key, .label = label},
                                   section.key == model_.SelectedSection()).activated)
                model_.SelectSection(section.key);
        }
    }

    void SettingsEditorView::RenderSection(
        ui::UiContext &context, const settings::SettingsEditorSnapshot &snapshot,
        const settings::SettingsEditorSection &section)
    {
        EditorSettingsDraft *const draft = model_.Draft(section.key);
        if (draft == nullptr)
        {
            context.Text("Section values are unavailable.", ui::UiTextRole::Warning);
            return;
        }

        context.Section(section.label);
        if (section.apply_policy == settings::SettingApplyPolicy::RestartRequired)
        {
            context.Text("Restart required", ui::UiTextRole::Warning);
            context.WrappedText(
                "Accepted changes update next-launch settings. The current device is unchanged until restart.");
        }
        else
        {
            const auto provider = snapshot.provider_available.find(section.key);
            const bool available = provider != snapshot.provider_available.end() &&
                                   provider->second;
            context.Text(available ? "Live" : "Live provider unavailable",
                         available ? ui::UiTextRole::Success : ui::UiTextRole::Warning);
            if (!available)
                context.WrappedText(
                    "This section is configured but has no live provider in the current host.");
        }

        RenderStatus(context, draft, section, snapshot);

        context.Section("Properties");
        const std::array<ui::UiTableColumn, 2> property_columns{{
            {"Property", 220.0F}, {"Value", 0.0F}}};
        context.Table("settings.properties", property_columns, 0.0F, false, [&]
        {
          std::unordered_set<std::string> rendered_color_groups;
          for (const settings::SettingPropertyDefinition &property : section.properties)
          {
            const std::string property_label = property.metadata.display_name.empty()
                ? property.key : property.metadata.display_name;
            if (property.metadata.semantic == reflection::ReflectionWidgetSemantic::Color &&
                !property.metadata.category.empty())
            {
                const auto channels = FindColorChannels(section, property.metadata.category);
                if (channels)
                {
                    if (!rendered_color_groups.insert(property.metadata.category).second)
                        continue;
                    const std::string row_id = "settings.color.row." + section.key + "." +
                                               property.metadata.category;
                    context.TableRow(row_id, false, property.metadata.category);
                    context.TableColumn();
                    context.Text(property.metadata.category);
                    context.TableColumn();
                    const auto color = ReadColor(*channels, *draft);
                    if (!color)
                    {
                        context.Text("Unavailable color", ui::UiTextRole::Warning);
                        continue;
                    }
                    const std::string id = "settings.color." + section.key + "." +
                                           property.metadata.category;
                    const auto edit = context.ColorPicker(
                        {.id = id, .label = property.metadata.category,
                         .description = "Edit normalized RGBA color",
                         .enabled = !draft->pending_request.has_value(),
                         .disabled_reason = "A settings request is pending",
                         .show_label = false},
                        *color);
                    if (edit.changed)
                    {
                        const std::array<float, 4> values{
                            edit.value.r, edit.value.g, edit.value.b, edit.value.a};
                        for (std::size_t index = 0; index < channels->size(); ++index)
                            (void)model_.SetValue(
                                (*channels)[index]->key,
                                reflection::ReflectionValue{static_cast<double>(values[index])});
                    }
                    continue;
                }
            }

            const auto value = draft->values.find(property.key);
            const std::string row_id = "settings.property.row." + section.key + "." +
                                       property.key;
            context.TableRow(row_id, false, property_label);
            context.TableColumn();
            context.Text(property_label);
            context.TableColumn();
            if (value == draft->values.end())
            {
                context.Text("Unavailable value", ui::UiTextRole::Warning);
                continue;
            }
            const ui::UiEditResult edit = SettingsPropertyFieldsView::Draw(
                context, section.key, property, value->second,
                !draft->pending_request.has_value(), false);
            if (edit.changed)
            {
                reflection::ReflectionValue updated = value->second;
                std::visit([&updated](const auto &candidate)
                {
                    using Candidate = std::decay_t<decltype(candidate)>;
                    if constexpr (!std::is_same_v<Candidate, ui::UiColor>)
                        updated = candidate;
                }, edit.value);
                (void)model_.SetValue(property.key, updated);
            }
          }
        }, "Properties");
    }

    void SettingsEditorView::RenderActions(
        ui::UiContext &context, const settings::SettingsEditorSection &section,
        const settings::SettingsEditorSnapshot &snapshot, EditorSettingsDraft &draft)
    {
        const bool pending = draft.pending_request.has_value();
        const bool provider_missing = section.apply_policy == settings::SettingApplyPolicy::Live &&
            (!snapshot.provider_available.contains(section.key) ||
             !snapshot.provider_available.at(section.key));
        const bool has_changes = DraftHasChanges(draft);
        if (context.Button({.id = "settings.apply", .label = "Apply",
                            .enabled = !pending && !provider_missing && has_changes &&
                                       draft.state != EditorSettingsEditState::Conflict})
                .activated)
            (void)model_.Apply(*access_, section.key);

        if (draft.state == EditorSettingsEditState::Conflict)
        {
            context.SameLine();
            if (context.Button({.id = "settings.rebase", .label = "Rebase draft"}).activated)
                (void)model_.Rebase(section.key);
            context.Text("Review the updated values before applying.", ui::UiTextRole::Muted);
        }
        context.SameLine();
        if (context.Button({.id = "settings.revert", .label = "Revert",
                            .enabled = !pending && has_changes}).activated)
            model_.Revert(section.key);
        context.SameLine();
        if (context.Button({.id = "settings.defaults", .label = "Restore defaults",
                            .enabled = !pending}).activated)
            model_.RestoreDefaults(section.key);

        const bool save_pending = SavePending(model_);
        const bool can_save_project = ScopeAllowed(section, settings::SettingSaveScope::Project);
        context.SameLine();
        if (context.Button({.id = "settings.save.project", .label = "Save to project",
                            .enabled = can_save_project && !pending && !save_pending}).activated)
        {
            save_scope_ = settings::SettingSaveScope::Project;
            save_section_ = section.key;
            (void)model_.Save(*access_, settings::SettingSaveScope::Project, section.key);
        }
        const bool can_save_user = ScopeAllowed(section, settings::SettingSaveScope::User);
        context.SameLine();
        if (context.Button({.id = "settings.save.user", .label = "Save to user",
                            .enabled = can_save_user && !pending && !save_pending}).activated)
        {
            save_scope_ = settings::SettingSaveScope::User;
            save_section_ = section.key;
            (void)model_.Save(*access_, settings::SettingSaveScope::User, section.key);
        }
        context.Text("Save writes accepted values; unsubmitted drafts are not included.",
                     ui::UiTextRole::Muted);
    }

    void SettingsEditorView::RenderStatus(
        ui::UiContext &context, const EditorSettingsDraft *draft,
        const settings::SettingsEditorSection &section,
        const settings::SettingsEditorSnapshot &snapshot)
    {
        if (draft != nullptr)
        {
            const ui::UiTextRole role = draft->state == EditorSettingsEditState::Rejected
                                            ? ui::UiTextRole::Error
                                        : draft->state == EditorSettingsEditState::Conflict
                                            ? ui::UiTextRole::Warning
                                        : draft->state == EditorSettingsEditState::Applied
                                            ? ui::UiTextRole::Success
                                            : ui::UiTextRole::Muted;
            context.Text(EditStateLabel(draft->state), role);
            if (!draft->diagnostic.empty())
                context.WrappedText(draft->diagnostic);
        }
        if (save_section_ == section.key && model_.LastSaveResult().has_value())
        {
            const settings::SettingsSaveRequestResult &save = *model_.LastSaveResult();
            if (save.status != settings::SettingsSaveRequestStatus::Pending || save_scope_)
            {
                const char *label = save.status == settings::SettingsSaveRequestStatus::Succeeded
                                        ? "Saved"
                                    : save.status == settings::SettingsSaveRequestStatus::Pending
                                        ? "Saving"
                                        : "Save failed";
                context.WrappedText(std::string{label} + ": " + save.diagnostic);
            }
        }
        const settings::SettingsStoreSnapshot &store =
            save_scope_ == settings::SettingSaveScope::Project
                ? snapshot.project_store
                : snapshot.user_store;
        if (!store.writable)
        {
            for (const settings::SettingsStoreDiagnostic &diagnostic : store.diagnostics)
            {
                if (diagnostic.section_key.empty() || diagnostic.section_key == section.key)
                    context.WrappedText("Save unavailable: " + diagnostic.message);
            }
        }
    }

    void SettingsEditorView::RenderCloseConfirmation(ui::UiContext &context)
    {
        if (!close_confirmation_requested_)
            return;

        context.Section("Unsaved settings");
        context.WrappedText(
            "This window has unsubmitted settings drafts. Conflicted drafts must be rebased or discarded before they can be applied.");
        if (context.Button({.id = "settings.close.apply", .label = "Apply all drafts"}).activated)
        {
            (void)model_.ApplyAll(*access_);
            close_after_apply_ = true;
            close_retry_pending_ = true;
            close_confirmation_requested_ = false;
        }
        context.SameLine();
        if (context.Button({.id = "settings.close.discard", .label = "Discard all"}).activated)
        {
            for (const settings::SettingsEditorSection &section : model_.Snapshot().sections)
                model_.Revert(section.key);
            close_requested_ = true;
            close_confirmation_requested_ = false;
        }
        context.SameLine();
        if (context.Button({.id = "settings.close.cancel", .label = "Cancel"}).activated)
        {
            close_cancelled_ = true;
            close_confirmation_requested_ = false;
        }
    }
}
