#ifndef KPENGINE_MODULE_LIVE2D_COMMANDS_COMMANDS_H
#define KPENGINE_MODULE_LIVE2D_COMMANDS_COMMANDS_H

#include "command/command_declaration.h"
#include "engine/module/live2d/live2d_commands.commands.generated.h"

KP_COMMAND(Live2DModelReport,
    Name("live2d.model.report"), Provider("Live2DRuntime"),
    Description("Report the loaded Live2D product's drawable and blend-mode counts"),
    Category(Engine), Thread(Game), Flags(AgentAllowed, LuaAllowed),
    Modes("live2d-viewer"), Registration(ProviderAttached), Arguments())

#endif
