#pragma once

#include "command/command_declaration.h"
#include "engine/runtime/level/level_commands.commands.generated.h"

KP_COMMAND(LevelReload,
    Name("level.reload"), Provider("RuntimeLevel"),
    Description("Unload and recreate the active startup level"),
    Category(Gameplay), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(StartupLevel), Arguments())
