#include "editor/ui/component/editor_console_component.h"

#include <string>
#include <utility>

#include "editor_ui/ui_backend.h"

namespace kpengine::editor
{
    EditorConsoleComponent::EditorConsoleComponent(runtime::command::CommandRegistry *registry)
        : model_(registry)
    {}

    EditorConsoleComponent::~EditorConsoleComponent() = default;

    void EditorConsoleComponent::Update(const bool visible)
    {
        (void)visible;
        model_.Pump();
    }

    void EditorConsoleComponent::DrawContent(ui::UiContext &context)
    {
        const auto &output = model_.Output();
        if (output.empty())
            context.Text("No command output", ui::UiTextRole::Muted);
        else
            context.VirtualList("console.output", output.size(), 18.0f, true,
                [this, &context](const ui::UiListRange range)
                {
                    const auto &lines = model_.Output();
                    for (std::size_t index = range.first; index < range.last; ++index)
                        context.Text(lines[index]);
                });

        const auto edit = context.TextInput(
            {.id = "console.command", .label = "Command",
             .hint = "Enter a command; Tab completes; Up/Down browse history",
             .show_label = false, .text_submit_on_enter = true,
             .text_complete_on_tab = true, .text_history_navigation = true,
             .request_focus = std::exchange(focus_input_, false),
             .text_revision = input_revision_,
             .text_input_handler = [this](const ui::UiTextInputRequest &request)
             {
                 using runtime::command::ConsoleInputEvent;
                 ConsoleInputEvent event = ConsoleInputEvent::Edited;
                 switch (request.event)
                 {
                 case ui::UiTextInputEvent::Complete: event = ConsoleInputEvent::Complete; break;
                 case ui::UiTextInputEvent::HistoryPrevious: event = ConsoleInputEvent::HistoryPrevious; break;
                 case ui::UiTextInputEvent::HistoryNext: event = ConsoleInputEvent::HistoryNext; break;
                 case ui::UiTextInputEvent::Edited: break;
                 }
                 const auto result = model_.HandleInput(event, request.text, request.cursor);
                 if (!result) return std::optional<ui::UiTextInputReplacement>{};
                 ++input_revision_;
                 return std::optional<ui::UiTextInputReplacement>{{result->text, result->cursor,
                     result->selection_start, result->selection_end}};
             }}, input_text_);
        input_text_ = edit.value;
        if (edit.activated)
        {
            model_.Submit(input_text_);
            input_text_.clear();
            ++input_revision_;
        }

        const auto &completions = model_.Completions();
        if (!completions.empty())
        {
            context.Section("Completions");
            for (std::size_t index = 0; index < completions.size(); ++index)
            {
                const std::string id = "console.completion." + std::to_string(index);
                if (context.Selectable({.id = id, .label = completions[index]}, false).activated)
                {
                    const auto replacement = model_.ReplaceCurrentToken(
                        input_text_, completions[index]);
                    input_text_ = replacement.text;
                    ++input_revision_;
                    model_.ClearCompletions();
                    focus_input_ = true;
                    break;
                }
            }
        }
    }
}
