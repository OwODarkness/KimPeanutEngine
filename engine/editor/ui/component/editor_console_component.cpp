#include "editor/ui/component/editor_console_component.h"

#include <algorithm>
#include <array>
#include <string>
#include <utility>

#include "editor_ui/ui_backend.h"

namespace kpengine::editor
{
    EditorConsoleComponent::EditorConsoleComponent(runtime::command::CommandRegistry *registry,
                                                   ConsoleSources sources)
        : model_(registry), sources_(std::move(sources))
    {}

    EditorConsoleComponent::~EditorConsoleComponent() = default;

    void EditorConsoleComponent::Update(const bool visible)
    {
        if (!visible) opening_ = true;
        model_.Pump();
    }

    void EditorConsoleComponent::DrawContent(ui::UiContext &context)
    {
        const auto progress = sources_.lab ? sources_.lab() : render::ShaderLabProgress{};
        const bool opening = std::exchange(opening_, false);
        if (opening)
        {
            // A draft always takes priority over following a newly started run.
            if (input_text_.empty() && (progress.busy ||
                (first_open_ && progress.history && !progress.history->empty())))
                tool_ = Tool::ShaderLab;
            first_open_ = false;
            focus_input_ = tool_ == Tool::Cli;
        }

        constexpr std::array names{"CLI", "Shader Lab", "Render Graph"};
        constexpr std::array ids{"console.cli", "console.lab", "console.graph"};
        constexpr int count = static_cast<int>(names.size());
        const auto select = [&](int index)
        {
            tool_ = static_cast<Tool>(index);
            focus_input_ = tool_ == Tool::Cli;
        };
        const int cycle = context.FocusedToolShortcuts().cycle;
        if (cycle != 0) select((static_cast<int>(tool_) + cycle + count) % count);

        ui::UiTheme theme;
        theme.font = ui::UiFontRole::Code;
        theme.selected = {0.09F, 0.28F, 0.33F, 1.0F};
        theme.selected_hovered = {0.12F, 0.35F, 0.41F, 1.0F};
        theme.item_spacing_y = 5.0F;
        const auto style = context.Theme(theme);
        const float width = context.AvailableContent().x;
        const bool compact = width < 280.0F;
        for (int i = 0; i < count; ++i)
        {
            if (i) context.SameLine();
            const bool active = static_cast<int>(tool_) == i;
            const auto label = compact && i == 2 ? "Graph" : names[i];
            const float size = i == 0 ? 40.0F : (i == 1 ? 92.0F : compact ? 58.0F : 110.0F);
            if (context.Selectable({.id = ids[i], .label = label, .width = size,
                    .text_role = active ? ui::UiTextRole::Accent : ui::UiTextRole::Primary,
                    .request_focus = opening && active && tool_ != Tool::Cli}, active).activated)
                select(i);
        }
        if (width >= 390.0F)
        {
            context.SameLine();
            context.Text("Tab / Shift+Tab", ui::UiTextRole::Muted);
        }
        if (width >= 690.0F && progress.history && !progress.history->empty() &&
            (tool_ != Tool::ShaderLab || progress.busy))
        {
            const auto &latest = progress.history->back();
            context.SameLine();
            context.Text("    " + latest.initiator + " / Lab #" + std::to_string(latest.experiment) +
                         "  " + (progress.busy ? progress.phase : latest.state),
                         progress.busy ? ui::UiTextRole::Accent : ui::UiTextRole::Muted);
        }

        switch (tool_)
        {
        case Tool::Cli: DrawCli(context); break;
        case Tool::ShaderLab: lab_.Draw(context, progress); break;
        case Tool::Graph: graph_.Draw(context, sources_.graph ? sources_.graph() : nullptr); break;
        }
    }

    void EditorConsoleComponent::DrawCli(ui::UiContext &context)
    {
        const auto edit = context.TextInput(
            {.id = "console.command", .label = "Command",
             .hint = "Command    Ctrl+Space complete    Up/Down history",
             .width = context.AvailableContent().x,
             .show_label = false, .text_submit_on_enter = true,
             .text_complete_on_shortcut = true, .text_history_navigation = true,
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
            constexpr std::size_t kVisibleCompletions = 8;
            context.Section("Completions");
            if (completions.size() > kVisibleCompletions)
                context.Text("More matches; keep typing to narrow.", ui::UiTextRole::Muted);
            for (std::size_t index = 0; index < std::min(completions.size(), kVisibleCompletions); ++index)
            {
                const std::string id = "console.completion." + completions[index];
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

        // The scrolling output consumes the remaining height; keep controls above it.
        const auto &output = model_.Output();
        if (output.empty() && completions.empty())
        {
            context.Text("Ready", ui::UiTextRole::Success);
            context.SameLine();
            context.Text("help   stats   render.lab.describe", ui::UiTextRole::Muted);
        }
        else if (!output.empty())
            context.VirtualList("console.output", output.size(), 18.0f, true,
                [this, &context](const ui::UiListRange range)
                {
                    const auto &lines = model_.Output();
                    for (std::size_t index = range.first; index < range.last; ++index)
                        context.Text(lines[index]);
                });
    }
}
