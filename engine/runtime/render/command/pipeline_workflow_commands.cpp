#include "pipeline_workflow_commands.h"
#include "pipeline_workflow_commands.commands.h"
#include <nlohmann/json.hpp>

namespace kpengine::render
{
    namespace specs = command::generated::engine_runtime_render_command_pipeline_workflow_commands_commands;
    PipelineWorkflowCommands RegisterPipelineWorkflowCommands(command::CommandRegistry &registry,
        std::function<std::string(std::string_view)> execute)
    {
        if (!execute) return {{}, "Pipeline workflow execution is unavailable", false};
        const auto handle = [execute = std::move(execute)](const command::CommandCall &call, const command::CommandContext &) {
            command::CommandResult result;
            try
            {
                auto request = nlohmann::json::parse(std::get<std::string>(call.arguments.at("request_json")));
                const auto operation = call.name.substr(std::string("render.pipeline.").size());
                request["op"] = operation == "test" ? "test-recipe" : operation;
                auto response = execute(request.dump());
                const auto value = nlohmann::json::parse(response);
                result.status = value.value("status", "") == "rejected" ? command::CommandStatus::Failed : command::CommandStatus::Success;
                result.message = value.value("status", "pipeline_workflow");
                result.structured_json.emplace("pipeline", std::move(response));
            }
            catch (const std::exception &error) { result.status = command::CommandStatus::InvalidArguments; result.message = error.what(); }
            return result;
        };
        std::array<command::CommandDesc, 12> descriptions{
            specs::Bind_PipelineCatalog(handle), specs::Bind_PipelineIndex(handle), specs::Bind_PipelineDescribe(handle),
            specs::Bind_PipelineConsumers(handle), specs::Bind_PipelineImpact(handle), specs::Bind_PipelineValidate(handle),
            specs::Bind_PipelineStatus(handle), specs::Bind_PipelineRecipes(handle), specs::Bind_PipelineTest(handle), specs::Bind_PipelineDiscard(handle),
            specs::Bind_PipelineActivate(handle), specs::Bind_PipelineRollback(handle)};
        PipelineWorkflowCommands result;
        for (size_t i = 0; i < descriptions.size(); ++i)
        {
            auto registration = registry.Register(std::move(descriptions[i]));
            if (!registration.IsSuccess()) { result.diagnostic = registration.diagnostic; return result; }
            result.registrations[i] = std::move(registration.registration);
        }
        result.succeeded = true; return result;
    }
}
