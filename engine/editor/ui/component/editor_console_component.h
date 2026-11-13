#ifndef KPENGINE_EDITOR_CONSOLE_COMPONENT_H
#define KPENGINE_EDITOR_CONSOLE_COMPONENT_H

#include <cstdint>
#include <string>

#include "editor/ui/component/editor_panel_content.h"
#include "editor_ui/ui_types.h"
#include "runtime/command/editor/command_console_model.h"

namespace kpengine::editor
{
    class EditorConsoleComponent final : public EditorPanelContent
    {
    public:
        explicit EditorConsoleComponent(runtime::command::CommandRegistry *registry);
        ~EditorConsoleComponent() override;

        void RequestInputFocus() noexcept
        {
            model_.ClearCompletions();
            focus_input_ = true;
        }

        void DrawContent(ui::UiContext &context) override;

    private:
        void Update(bool visible) override;

        runtime::command::CommandConsoleModel model_;
        bool focus_input_ = false;
        std::string input_text_;
        std::uint64_t input_revision_ = 0;
    };
}

#endif
