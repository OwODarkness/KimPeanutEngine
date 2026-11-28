#ifndef KPENGINE_RUNTIME_COMMAND_COMMAND_REGISTRY_COMMANDS_H
#define KPENGINE_RUNTIME_COMMAND_COMMAND_REGISTRY_COMMANDS_H

#include "command/command_declaration.h"
#include "engine/runtime/command/command_registry.commands.generated.h"

KP_COMMAND(CommandsList,
    Name("commands.list"),
    Provider("RuntimeCommand"),
    Description("List registered command names"),
    Category(Engine), Thread(Immediate),
    Flags(AgentAllowed, LuaAllowed),
    Registration(RegistryConstructed),
    Arguments())

KP_COMMAND(Help,
    Name("help"),
    Provider("RuntimeCommand"),
    Description("Show command help; omit 'name' to list commands"),
    Category(Engine), Thread(Immediate),
    Flags(AgentAllowed, LuaAllowed),
    Registration(RegistryConstructed),
    Arguments(Arg(name, String, Optional)))

#endif
