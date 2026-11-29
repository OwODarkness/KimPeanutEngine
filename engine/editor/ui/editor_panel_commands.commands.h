#pragma once

#include "command/command_declaration.h"
#include "engine/editor/ui/editor_panel_commands.commands.generated.h"

KP_COMMAND(EditorPanelList, Name("editor.panel.list"), Provider("EditorPanel"),
    Description("List editor panels and their current placement"), Category(Debug), Thread(Game),
    Flags(AgentAllowed, LuaAllowed), Registration(ProviderAttached),
    Arguments())

KP_COMMAND(EditorPanelShow, Name("editor.panel.show"), Provider("EditorPanel"),
    Description("Open and activate an editor panel"), Category(Debug), Thread(Game),
    Flags(AgentAllowed, MutatesState), Registration(ProviderAttached),
    Arguments(Arg(id, String, Required)))

KP_COMMAND(EditorPanelFocus, Name("editor.panel.focus"), Provider("EditorPanel"),
    Description("Activate an open editor panel"), Category(Debug), Thread(Game),
    Flags(AgentAllowed, MutatesState), Registration(ProviderAttached),
    Arguments(Arg(id, String, Required)))
