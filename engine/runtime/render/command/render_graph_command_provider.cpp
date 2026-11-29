#include "render/render_graph/render_graph_inspection.h"
#include "render_graph_command_provider.h"
#include "render_graph_commands.commands.h"

namespace kpengine::render
{
    namespace command = runtime::command;
    namespace specs = command::generated::engine_runtime_render_command_render_graph_commands_commands;

    GraphInspectionCommandRegistration RegisterRenderGraphCommands(command::CommandRegistry &registry,
        std::function<std::shared_ptr<const RenderGraphObservationFrame>()> source,
        std::function<std::shared_ptr<const RenderGraphObservationFrame>()> failure_source)
    {
        GraphInspectionCommandRegistration result;
        if (!source) { result.diagnostic = "Graph inspection requires a published snapshot source"; return result; }
        auto inspector = std::make_shared<RenderGraphInspection>(std::move(source), std::move(failure_source));
        auto handle = [inspector](const command::CommandCall &call, const command::CommandContext &) {
            GraphInspectionRequest request;
            request.operation = call.name.substr(std::string_view("render.graph.").size());
            auto read = [&](const char *name, auto &value) {
                const auto found = call.arguments.find(name);
                if (found != call.arguments.end())
                    if (const auto *typed = std::get_if<std::decay_t<decltype(value)>>(&found->second)) value = *typed;
            };
            read("pass_id", request.pass_id); read("outcome", request.outcome); read("kind", request.kind); read("token", request.token); read("other_token", request.other_token); read("id", request.id);
            read("offset", request.offset); read("limit", request.limit);
            auto response = inspector->Query(request);
            command::CommandResult result;
            result.status = response.succeeded ? command::CommandStatus::Success : command::CommandStatus::Failed;
            result.message = response.code;
            result.structured_json.emplace("graph", std::move(response.json));
            return result;
        };
        std::array<command::CommandDesc, 6> descriptions{
            specs::Bind_GraphSnapshot(handle), specs::Bind_GraphPass(handle), specs::Bind_GraphResource(handle),
            specs::Bind_GraphExplain(handle), specs::Bind_GraphDiff(handle), specs::Bind_GraphCapabilities(handle)};
        for (size_t i = 0; i < descriptions.size(); ++i)
        {
            auto registration = registry.Register(std::move(descriptions[i]));
            if (!registration.IsSuccess()) { result.diagnostic = registration.diagnostic; return result; }
            result.registrations[i] = std::move(registration.registration);
        }
        result.succeeded = true;
        return result;
    }
}
