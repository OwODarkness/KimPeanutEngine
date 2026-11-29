#include "command_console_model.h"

#include <algorithm>
#include <mutex>
#include <utility>
#include <variant>

#include "runtime/command/command_parser.h"

namespace kpengine::runtime::command
{
    namespace
    {
        constexpr std::size_t kMaxHistoryEntries = 64;
        constexpr std::size_t kMaxOutputEntries = 128;

        const char *StatusName(const CommandStatus status)
        {
            switch (status)
            {
            case CommandStatus::Success: return "success";
            case CommandStatus::InvalidArguments: return "invalid arguments";
            case CommandStatus::NotFound: return "not found";
            case CommandStatus::Denied: return "denied";
            case CommandStatus::Busy: return "busy";
            case CommandStatus::Pending: return "pending";
            case CommandStatus::Failed: return "failed";
            case CommandStatus::Cancelled: return "cancelled";
            case CommandStatus::Shutdown: return "shutdown";
            case CommandStatus::WrongThread: return "wrong thread";
            }
            return "unknown";
        }

        const std::string *FindString(const CommandData &data, const std::string &name)
        {
            const auto found = data.find(name);
            return found == data.end() ? nullptr : std::get_if<std::string>(&found->second);
        }

        const std::uint64_t *FindUnsigned(const CommandData &data, const std::string &name)
        {
            const auto found = data.find(name);
            return found == data.end() ? nullptr : std::get_if<std::uint64_t>(&found->second);
        }

        const bool *FindBoolean(const CommandData &data, const std::string &name)
        {
            const auto found = data.find(name);
            return found == data.end() ? nullptr : std::get_if<bool>(&found->second);
        }

        std::string ValueText(const CommandValue &value)
        {
            if (const auto *item = std::get_if<std::string>(&value)) return *item;
            if (const auto *item = std::get_if<bool>(&value)) return *item ? "true" : "false";
            if (const auto *item = std::get_if<std::int64_t>(&value)) return std::to_string(*item);
            if (const auto *item = std::get_if<std::uint64_t>(&value)) return std::to_string(*item);
            if (const auto *item = std::get_if<double>(&value)) return std::to_string(*item);
            return "null";
        }

        std::pair<std::size_t, std::size_t> TokenRange(
            const std::string_view text, const std::size_t cursor)
        {
            const std::size_t position = std::min(cursor, text.size());
            const std::size_t before = position == 0 ? std::string_view::npos
                : text.find_last_of(" \t\r\n", position - 1);
            const std::size_t start = before == std::string_view::npos ? 0 : before + 1;
            const std::size_t after = text.find_first_of(" \t\r\n", position);
            return {start, after == std::string_view::npos ? text.size() : after};
        }
    }

    struct CommandConsoleModel::State
    {
        std::mutex mutex;
        std::deque<CommandResult> completed_results;
    };

    CommandConsoleModel::CommandConsoleModel(CommandRegistry *registry)
        : registry_(registry), state_(std::make_shared<State>())
    {}

    CommandConsoleModel::~CommandConsoleModel() { state_.reset(); }

    void CommandConsoleModel::Pump() { DrainCompletions(); }

    std::optional<ConsoleInputReplacement> CommandConsoleModel::HandleInput(
        const ConsoleInputEvent event, const std::string_view text, const std::size_t cursor)
    {
        input_cursor_ = std::min(cursor, text.size());
        if (event == ConsoleInputEvent::Edited || event == ConsoleInputEvent::Complete)
        {
            completion_candidates_.clear();
            if (registry_ == nullptr) return std::nullopt;
            const auto [start, end] = TokenRange(text, input_cursor_);
            const std::string_view prefix = text.substr(start, input_cursor_ - start);
            if (event == ConsoleInputEvent::Edited && prefix.empty()) return std::nullopt;
            if (text.substr(0, start).find_first_not_of(" \t\r\n") == std::string_view::npos)
                completion_candidates_ = registry_->CompleteCommandNames(prefix);
            else
                completion_candidates_ = CommandParser::Complete(
                    text.substr(0, input_cursor_), registry_->List());
            if (event == ConsoleInputEvent::Edited || completion_candidates_.size() != 1)
                return std::nullopt;

            std::string replaced(text);
            replaced.replace(start, end - start, completion_candidates_.front());
            const std::size_t next_cursor = start + completion_candidates_.front().size();
            completion_candidates_.clear();
            input_cursor_ = next_cursor;
            return ConsoleInputReplacement{replaced, next_cursor, next_cursor, next_cursor};
        }

        if (history_.empty()) return std::nullopt;
        if (event == ConsoleInputEvent::HistoryPrevious)
        {
            if (history_cursor_ < 0) history_cursor_ = static_cast<int>(history_.size()) - 1;
            else if (history_cursor_ > 0) --history_cursor_;
        }
        else if (event == ConsoleInputEvent::HistoryNext && history_cursor_ >= 0)
        {
            ++history_cursor_;
            if (history_cursor_ >= static_cast<int>(history_.size())) history_cursor_ = -1;
        }
        const std::string value = history_cursor_ < 0
            ? std::string{} : history_[static_cast<std::size_t>(history_cursor_)];
        input_cursor_ = value.size();
        completion_candidates_.clear();
        return ConsoleInputReplacement{value, value.size(), value.size(), value.size()};
    }

    void CommandConsoleModel::Submit(const std::string_view command_text)
    {
        const std::string text(command_text);
        input_cursor_ = 0;
        history_cursor_ = -1;
        completion_candidates_.clear();
        if (text.empty()) return;

        const auto previous = std::find(history_.begin(), history_.end(), text);
        if (previous != history_.end()) history_.erase(previous);
        history_.push_back(text);
        while (history_.size() > kMaxHistoryEntries) history_.pop_front();
        AppendOutput("> " + text);
        if (registry_ == nullptr)
        {
            AppendOutput("[failed] command registry unavailable");
            return;
        }

        const std::weak_ptr<State> weak_state = state_;
        const CommandResult result = registry_->ExecuteText(text,
            {CommandOrigin::UserConsole, CommandThread::Immediate},
            [weak_state](const CommandResult &completed)
            {
                if (const auto state = weak_state.lock())
                {
                    std::scoped_lock lock(state->mutex);
                    state->completed_results.push_back(completed);
                }
            });
        AppendResult(result);
    }

    ConsoleInputReplacement CommandConsoleModel::ReplaceCurrentToken(const std::string_view text,
        const std::string_view replacement)
    {
        const auto [start, end] = TokenRange(text, input_cursor_);
        std::string updated(text);
        updated.replace(start, end - start, replacement);
        input_cursor_ = start + replacement.size();
        completion_candidates_.clear();
        return {std::move(updated), input_cursor_, input_cursor_, input_cursor_};
    }

    void CommandConsoleModel::DrainCompletions()
    {
        if (!state_) return;
        std::deque<CommandResult> results;
        {
            std::scoped_lock lock(state_->mutex);
            results.swap(state_->completed_results);
        }
        for (const CommandResult &result : results) AppendResult(result);
    }

    void CommandConsoleModel::AppendResult(const CommandResult &result)
    {
        std::string line = "[" + std::string(StatusName(result.status)) + "]";
        if (!result.message.empty()) line += " " + result.message;
        if (result.request_id != 0) line += " (#" + std::to_string(result.request_id) + ")";
        if (const std::string *path = FindString(result.data, "output_path");
            path != nullptr && !path->empty()) line += " -> " + *path;
        AppendOutput(std::move(line));

        const std::uint64_t *count = FindUnsigned(result.data, "count");
        const std::uint64_t *total = FindUnsigned(result.data, "total_count");
        const bool *has_more = FindBoolean(result.data, "has_more");
        if (total != nullptr && has_more != nullptr)
        {
            AppendOutput("  Actors: showing " + std::to_string(count != nullptr ? *count : 0) +
                " of " + std::to_string(*total) + (*has_more ? " (more available)" : ""));
            const std::uint64_t rows = count != nullptr ? std::min<std::uint64_t>(*count, 64) : 0;
            for (std::uint64_t index = 0; index < rows; ++index)
            {
                const std::string prefix = "actors." + std::to_string(index) + ".";
                const auto *id = FindUnsigned(result.data, prefix + "id");
                const auto *generation = FindUnsigned(result.data, prefix + "generation");
                if (id == nullptr || generation == nullptr) continue;
                const auto *name = FindString(result.data, prefix + "name");
                const auto *state = FindString(result.data, prefix + "state");
                const bool *has_root = FindBoolean(result.data, prefix + "has_root_component");
                std::string item = "  " + (name != nullptr && !name->empty() ? *name : "<unnamed>") +
                    " (" + std::to_string(*id) + ":" + std::to_string(*generation) + ")";
                if (state != nullptr) item += " state=" + *state;
                if (has_root != nullptr) item += *has_root ? " root=yes" : " root=no";
                AppendOutput(std::move(item));
            }
            return;
        }
        for (const auto &[name, value] : result.data) AppendOutput("  " + name + " = " + ValueText(value));
    }

    void CommandConsoleModel::AppendOutput(std::string text)
    {
        output_.push_back(std::move(text));
        while (output_.size() > kMaxOutputEntries) output_.pop_front();
    }
}
