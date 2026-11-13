#ifndef KPENGINE_RUNTIME_SETTINGS_EDITOR_H
#define KPENGINE_RUNTIME_SETTINGS_EDITOR_H

#include "editor_settings_model.h"
#include "settings_editor_view.h"

namespace kpengine::editor
{
    enum class SettingsEditorCloseDecision
    {
        Accept,
        Defer,
        Cancel,
        NoDecision,
    };

    // Owns Settings-specific update, view and deferred-close policy. The Editor
    // host adapts this lifecycle to its generic panel contract.
    class SettingsEditor final
    {
    public:
        explicit SettingsEditor(settings::ISettingsEditorAccess *access);

        void Update(bool visible);
        void RenderContent(ui::UiContext &context);
        SettingsEditorCloseDecision RequestClose();
        SettingsEditorCloseDecision PollCloseRequest();

    private:
        SettingsEditorModel model_;
        SettingsEditorView view_;
    };
}

#endif
