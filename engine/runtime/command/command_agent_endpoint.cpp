#include "command/command_agent_endpoint.h"
#include "engine_command_catalog_identity.generated.h"

#include <type_traits>
#include <utility>

#include <nlohmann/json.hpp>

namespace kpengine::runtime::command
{
    namespace
    {
        using Json = nlohmann::json;

        const char *StatusName(CommandStatus status)
        {
            switch (status)
            {
            case CommandStatus::Success: return "success";
            case CommandStatus::InvalidArguments: return "invalid_arguments";
            case CommandStatus::NotFound: return "not_found";
            case CommandStatus::Denied: return "denied";
            case CommandStatus::Busy: return "busy";
            case CommandStatus::Pending: return "pending";
            case CommandStatus::Failed: return "failed";
            case CommandStatus::Cancelled: return "cancelled";
            case CommandStatus::Shutdown: return "shutdown";
            case CommandStatus::WrongThread: return "wrong_thread";
            }
            return "failed";
        }

        Json ToJson(const CommandValue &value)
        {
            return std::visit([](const auto &item) -> Json
            {
                using Value = std::decay_t<decltype(item)>;
                if constexpr (std::is_same_v<Value, std::monostate>)
                {
                    return nullptr;
                }
                else
                {
                    return item;
                }
            }, value);
        }

        Json ToJson(const CommandResult &result)
        {
            Json data = Json::object();
            for (const auto &[name, value] : result.data)
            {
                data[name] = ToJson(value);
            }
            try
            {
                for (const auto &[name, value] : result.structured_json)
                {
                    if (data.contains(name))
                    {
                        return ToJson(CommandResult{CommandStatus::Failed,
                            "Command result has conflicting structured field '" + name + "'",
                            result.request_id, {}});
                    }
                    Json structured = Json::parse(value);
                    if (!structured.is_object())
                    {
                        return ToJson(CommandResult{CommandStatus::Failed,
                            "Structured command result field '" + name + "' must contain a JSON object",
                            result.request_id, {}});
                    }
                    data[name] = std::move(structured);
                }
            }
            catch (const Json::exception &exception)
            {
                return ToJson(CommandResult{CommandStatus::Failed,
                    std::string{"Invalid structured command result: "} + exception.what(),
                    result.request_id, {}});
            }
            return {{"status", StatusName(result.status)}, {"message", result.message},
                    {"request_id", result.request_id}, {"data", std::move(data)}};
        }

        const char *ValueTypeName(const CommandValueType type)
        {
            switch (type)
            {
            case CommandValueType::Boolean: return "boolean";
            case CommandValueType::SignedInteger: return "signed_integer";
            case CommandValueType::UnsignedInteger: return "unsigned_integer";
            case CommandValueType::Float: return "float";
            case CommandValueType::String: return "string";
            case CommandValueType::Enum: return "enum";
            }
            return "string";
        }

        const char *CategoryName(const CommandCategory category)
        {
            switch (category)
            {
            case CommandCategory::Engine: return "engine";
            case CommandCategory::Render: return "render";
            case CommandCategory::Gameplay: return "gameplay";
            case CommandCategory::Script: return "script";
            case CommandCategory::Debug: return "debug";
            case CommandCategory::Test: return "test";
            }
            return "engine";
        }

        const char *ThreadName(const CommandThread thread)
        {
            switch (thread)
            {
            case CommandThread::Immediate: return "immediate";
            case CommandThread::Game: return "game";
            case CommandThread::Render: return "render";
            case CommandThread::Async: return "async";
            }
            return "immediate";
        }

        Json FlagNames(const CommandFlags flags)
        {
            Json names = Json::array();
            if (HasCommandFlag(flags, CommandFlags::DevelopmentOnly)) names.push_back("development_only");
            if (HasCommandFlag(flags, CommandFlags::EditorOnly)) names.push_back("editor_only");
            if (HasCommandFlag(flags, CommandFlags::LuaAllowed)) names.push_back("lua_allowed");
            if (HasCommandFlag(flags, CommandFlags::AgentAllowed)) names.push_back("agent_allowed");
            if (HasCommandFlag(flags, CommandFlags::MutatesState)) names.push_back("mutates_state");
            if (HasCommandFlag(flags, CommandFlags::Destructive)) names.push_back("destructive");
            return names;
        }

        Json ToJson(const CommandDesc &descriptor)
        {
            Json arguments = Json::array();
            for (const CommandArgumentDesc &argument : descriptor.schema.arguments)
            {
                Json item{{"name", argument.name},
                          {"type", ValueTypeName(argument.type)},
                          {"required", argument.required},
                          {"enum_values", argument.enum_values}};
                if (!std::holds_alternative<std::monostate>(argument.default_value))
                {
                    item["default"] = ToJson(argument.default_value);
                }
                arguments.push_back(std::move(item));
            }
            return {{"name", descriptor.name}, {"provider", descriptor.provider},
                    {"help", descriptor.help}, {"category", CategoryName(descriptor.category)},
                    {"execution_thread", ThreadName(descriptor.execution_thread)},
                    {"flags", FlagNames(descriptor.flags)},
                    {"schema", {{"arguments", std::move(arguments)}}}};
        }

        std::optional<CommandValue> ParseValue(const Json &value)
        {
            if (value.is_boolean()) return CommandValue{value.get<bool>()};
            if (value.is_number_unsigned()) return CommandValue{value.get<uint64_t>()};
            if (value.is_number_integer()) return CommandValue{value.get<int64_t>()};
            if (value.is_number_float()) return CommandValue{value.get<double>()};
            if (value.is_string()) return CommandValue{value.get<std::string>()};
            return std::nullopt;
        }
    }

    CommandAgentEndpoint::CommandAgentEndpoint(CommandRegistry &registry,
                                               CommandCapability capabilities,
                                               StartupStatusProvider startup_status_provider)
        : registry_(registry), capabilities_(capabilities),
          startup_status_provider_(std::move(startup_status_provider)) {}

    std::vector<CommandDesc> CommandAgentEndpoint::List() const { return registry_.List(); }

    CommandResult CommandAgentEndpoint::Execute(const CommandCall &call) const
    {
        return registry_.Execute(call, {CommandOrigin::Agent, CommandThread::Immediate, capabilities_});
    }

    std::optional<CommandResult> CommandAgentEndpoint::Poll(uint64_t request_id) const
    {
        return registry_.TakeCompletion(request_id);
    }

    bool CommandAgentEndpoint::Cancel(uint64_t request_id) const
    {
        return registry_.CancelRequest(request_id);
    }

    std::optional<std::string> CommandAgentEndpoint::HandleBootstrapJsonLine(
        std::string_view request) const
    {
        try
        {
            const Json input = Json::parse(request);
            if (!input.is_object())
            {
                return std::nullopt;
            }
            const std::string operation = input.value("op", "");
            if (operation == "identity")
            {
                return Json{{"status", "success"},
                            {"definition_hash", KPENGINE_COMMAND_CATALOG_DEFINITION_HASH},
                            {"schema_version", KPENGINE_COMMAND_CATALOG_SCHEMA_VERSION},
                            {"build_configuration", KPENGINE_BUILD_CONFIGURATION}}.dump();
            }
            if (operation == "list")
            {
                Json commands = Json::array();
                for (const CommandDesc &descriptor : List())
                {
                    commands.push_back(ToJson(descriptor));
                }
                return Json{{"status", "success"}, {"commands", std::move(commands)}}.dump();
            }
            if (operation == "startup_status")
            {
                if (!startup_status_provider_)
                {
                    return Json{{"status", "unavailable"},
                                {"message", "Startup status is not available for this host"}}.dump();
                }
                const CommandAgentStartupStatus status = startup_status_provider_();
                return Json{{"status", "success"}, {"phase", status.phase},
                            {"display_label", status.display_label},
                            {"diagnostic", status.diagnostic},
                            {"progress", {{"completed_units", status.completed_units},
                                           {"total_units", status.total_units},
                                           {"total_known", status.total_known},
                                           {"fraction", status.fraction}}},
                            {"assets", {{"operations_started", status.asset_operations_started},
                                         {"operations_active", status.asset_operations_active},
                                         {"operations_succeeded", status.asset_operations_succeeded},
                                         {"operations_failed", status.asset_operations_failed}}}}.dump();
            }
            return std::nullopt;
        }
        catch (const Json::exception &)
        {
            return std::nullopt;
        }
    }

    std::string CommandAgentEndpoint::HandleJsonLine(std::string_view request) const
    {
        if (const std::optional<std::string> bootstrap = HandleBootstrapJsonLine(request))
        {
            return *bootstrap;
        }
        try
        {
            const Json input = Json::parse(request);
            const std::string operation = input.value("op", "");
            if (operation == "identity")
            {
                return Json{{"status", "success"},
                            {"definition_hash", KPENGINE_COMMAND_CATALOG_DEFINITION_HASH},
                            {"schema_version", KPENGINE_COMMAND_CATALOG_SCHEMA_VERSION},
                            {"build_configuration", KPENGINE_BUILD_CONFIGURATION}}.dump();
            }
            if (operation == "list")
            {
                Json commands = Json::array();
                for (const CommandDesc &descriptor : List())
                {
                    commands.push_back(ToJson(descriptor));
                }
                return Json{{"status", "success"}, {"commands", std::move(commands)}}.dump();
            }
            if (operation == "execute")
            {
                CommandCall call{input.value("command", ""), {}};
                if (input.contains("arguments") && input["arguments"].is_object())
                {
                    for (const auto &[name, value] : input["arguments"].items())
                    {
                        const auto parsed = ParseValue(value);
                        if (!parsed.has_value())
                        {
                            return ToJson(CommandResult{CommandStatus::InvalidArguments,
                                                        "argument '" + name + "' has unsupported JSON type", 0, {}}).dump();
                        }
                        call.arguments.emplace(name, *parsed);
                    }
                }
                return ToJson(Execute(call)).dump();
            }
            if (operation == "poll")
            {
                const uint64_t request_id = input.value("request_id", uint64_t{0});
                const auto result = Poll(request_id);
                return result.has_value() ? ToJson(*result).dump()
                                          : Json{{"status", "pending"}, {"request_id", request_id}}.dump();
            }
            if (operation == "cancel")
            {
                const uint64_t request_id = input.value("request_id", uint64_t{0});
                return Json{{"status", Cancel(request_id) ? "cancelled" : "not_found"},
                            {"request_id", request_id}}.dump();
            }
            return ToJson(CommandResult{CommandStatus::InvalidArguments,
                                        "op must be identity, list, startup_status, execute, poll, or cancel", 0, {}}).dump();
        }
        catch (const Json::exception &exception)
        {
            return ToJson(CommandResult{CommandStatus::InvalidArguments, exception.what(), 0, {}}).dump();
        }
    }
}
