#ifndef KPENGINE_EDITOR_UI_SESSION_COMMANDS_COMMANDS_H
#define KPENGINE_EDITOR_UI_SESSION_COMMANDS_COMMANDS_H

#include "command/command_declaration.h"
#include "engine/editor/ui/editor_ui_session_commands.commands.generated.h"

KP_COMMAND(UiSessions, Name("editor.ui.session.list"), Provider("Editor"),
    Description("List GUI sessions registered by Editor instances"), Category(Engine),
    Thread(Immediate), Flags(AgentAllowed), Registration(ProviderAttached), Arguments())
KP_COMMAND(UiSnapshot, Name("editor.ui.session.snapshot"), Provider("Editor"),
    Description("Query a completed Editor UI session frame"), Category(Engine),
    Thread(Immediate), Flags(AgentAllowed), Registration(ProviderAttached),
    Arguments(Arg(session_id, String, Optional),
        Arg(view, Enum, Optional, Default("visual"), Values("semantic", "spatial", "visual"))))

#endif
