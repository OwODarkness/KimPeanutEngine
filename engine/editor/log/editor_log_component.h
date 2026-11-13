#ifndef KPENGINE_EDITOR_LOG_COMPONENT_H
#define KPENGINE_EDITOR_LOG_COMPONENT_H

#include "editor/ui/component/editor_panel_content.h"
#include "editor/settings/editor_settings.h"
#include "runtime/core/log/editor/log_editor_view.h"

namespace kpengine{
    class LogSystem;
    namespace editor{
        class EditorLogComponent: public EditorPanelContent{
        public:
            EditorLogComponent(LogSystem* log_system, const LogLevelColorTable& colors);
            void SetColors(const LogLevelColorTable &colors);
            void DrawContent(ui::UiContext &context) override;
        private:
            LogSystem* log_system_;
            LogEditorView view_;
        };
    }
}

#endif
