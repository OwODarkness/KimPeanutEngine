#include "settings_editor.h"

#include <optional>

namespace kpengine::editor
{
    SettingsEditor::SettingsEditor(settings::ISettingsEditorAccess *access)
        : view_(model_, access)
    {
        if (access != nullptr)
            model_.Refresh(*access);
    }

    void SettingsEditor::Update(const bool visible)
    {
        if (visible)
            view_.BeforeWindowRender();
    }

    void SettingsEditor::RenderContent(ui::UiContext &context)
    {
        view_.RenderContent(context);
    }

    SettingsEditorCloseDecision SettingsEditor::RequestClose()
    {
        return view_.BeginCloseRequest(model_.HasDrafts(), model_.HasPending())
            ? SettingsEditorCloseDecision::Accept
            : SettingsEditorCloseDecision::Defer;
    }

    SettingsEditorCloseDecision SettingsEditor::PollCloseRequest()
    {
        const std::optional<bool> decision =
            view_.PollCloseRequest(model_.HasDrafts(), model_.HasPending());
        if (!decision)
            return SettingsEditorCloseDecision::NoDecision;
        return *decision ? SettingsEditorCloseDecision::Accept
                         : SettingsEditorCloseDecision::Cancel;
    }
}
