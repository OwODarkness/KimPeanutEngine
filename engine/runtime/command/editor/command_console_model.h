#ifndef KPENGINE_COMMAND_CONSOLE_MODEL_H
#define KPENGINE_COMMAND_CONSOLE_MODEL_H

#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "runtime/command/command_registry.h"

namespace kpengine::runtime::command
{
    enum class ConsoleInputEvent { Complete, HistoryPrevious, HistoryNext, Edited };

    struct ConsoleInputReplacement
    {
        std::string text;
        std::size_t cursor = 0;
        std::size_t selection_start = 0;
        std::size_t selection_end = 0;
    };

    // Command history, completion, execution and output belong to Command. The
    // Editor supplies only text-input events and renders the resulting lines.
    class CommandConsoleModel final
    {
    public:
        explicit CommandConsoleModel(CommandRegistry *registry);
        ~CommandConsoleModel();

        void Pump();
        std::optional<ConsoleInputReplacement> HandleInput(
            ConsoleInputEvent event, std::string_view text, std::size_t cursor);
        void Submit(std::string_view text);
        ConsoleInputReplacement ReplaceCurrentToken(std::string_view text,
                                                     std::string_view replacement);
        void ClearCompletions() noexcept { completion_candidates_.clear(); }
        const std::deque<std::string> &Output() const noexcept { return output_; }
        const std::vector<std::string> &Completions() const noexcept { return completion_candidates_; }

    private:
        struct State;
        void DrainCompletions();
        void AppendResult(const CommandResult &result);
        void AppendOutput(std::string text);

        CommandRegistry *registry_ = nullptr;
        std::shared_ptr<State> state_;
        int history_cursor_ = -1;
        std::size_t input_cursor_ = 0;
        std::deque<std::string> history_;
        std::deque<std::string> output_;
        std::vector<std::string> completion_candidates_;
    };
}

#endif
