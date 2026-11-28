#ifndef KPENGINE_RUNTIME_WINDOW_WINDOW_COMMANDS_COMMANDS_H
#define KPENGINE_RUNTIME_WINDOW_WINDOW_COMMANDS_COMMANDS_H

#include "command/command_declaration.h"
#include "engine/runtime/window/window_commands.commands.generated.h"

KP_COMMAND(WindowResize,
    Name("window.resize"),
    Provider("RuntimeWindow"),
    Description("Resize the active window's client area"),
    Category(Engine), Thread(Game),
    Flags(AgentAllowed, LuaAllowed, MutatesState),
    Registration(ProviderAttached),
    Requires(Window),
    Arguments(
        Arg(width, UnsignedInteger, Required),
        Arg(height, UnsignedInteger, Required)))

#endif
