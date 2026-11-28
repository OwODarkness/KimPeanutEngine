#ifndef KPENGINE_RUNTIME_COMMAND_COMMAND_AGENT_ENDPOINT_H
#define KPENGINE_RUNTIME_COMMAND_COMMAND_AGENT_ENDPOINT_H

#include <optional>
#include <functional>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "command/command_registry.h"

namespace kpengine::runtime::command
{
    struct CommandAgentStartupStatus
    {
        std::string phase;
        std::string display_label;
        std::string diagnostic;
        uint32_t completed_units = 0;
        uint32_t total_units = 0;
        bool total_known = false;
        float fraction = 0.0f;
        uint32_t asset_operations_started = 0;
        uint32_t asset_operations_active = 0;
        uint32_t asset_operations_succeeded = 0;
        uint32_t asset_operations_failed = 0;
    };

    // Structured, headless-facing adapter. It contains no Editor, window, or
    // transport state; hosts may send each JSON response over stdin/stdout, IPC,
    // or an automation connection.
    class CommandAgentEndpoint final
    {
    public:
        using StartupStatusProvider = std::function<CommandAgentStartupStatus()>;

        explicit CommandAgentEndpoint(CommandRegistry &registry,
                                      CommandCapability capabilities = CommandCapability::None,
                                      StartupStatusProvider startup_status_provider = {});

        std::vector<CommandDesc> List() const;
        CommandResult Execute(const CommandCall &call) const;
        std::optional<CommandResult> Poll(uint64_t request_id) const;
        bool Cancel(uint64_t request_id) const;

        // Handles bootstrap-safe, read-only operations without waiting for GameTick.
        std::optional<std::string> HandleBootstrapJsonLine(std::string_view request) const;

        // Accepts one JSON object and returns one JSON object. Supported ops are
        // "identity", "list", "execute", "poll", and "cancel".
        std::string HandleJsonLine(std::string_view request) const;

    private:
        CommandRegistry &registry_;
        CommandCapability capabilities_;
        StartupStatusProvider startup_status_provider_;
    };
}

#endif
