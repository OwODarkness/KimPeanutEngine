#pragma once

#include "command/command_declaration.h"
#include "engine/module/panel/panel_commands.commands.generated.h"

KP_COMMAND(PanelReport, Name("panel.report"), Provider("PanelRuntime"),
    Description("Report the loaded panel's glyph product, dot extent, and appearance"), Category(Engine), Thread(Game),
    Flags(AgentAllowed, LuaAllowed), Registration(ProviderAttached),
    Arguments())

KP_COMMAND(PanelText, Name("panel.text.set"), Provider("PanelRuntime"),
    Description("Replace the panel's first row of text"), Category(Engine), Thread(Game),
    Flags(AgentAllowed, LuaAllowed, MutatesState), Registration(ProviderAttached),
    Arguments(Arg(text, String, Required)))

KP_COMMAND(PanelAppearance, Name("panel.appearance.configure"), Provider("PanelRuntime"),
    Description("Change the panel's dot gap and colours; any omitted field is kept"), Category(Engine), Thread(Game),
    Flags(AgentAllowed, LuaAllowed, MutatesState), Registration(ProviderAttached),
    Arguments(Arg(dot_gap, Float, Optional), Arg(dot_color, String, Optional), Arg(background_color, String, Optional), Arg(accent_color, String, Optional), Arg(gradient, Float, Optional), Arg(gradient_axis, Enum, Optional, Values("horizontal", "vertical", "mirrored")), Arg(cycles_per_second, Float, Optional)))
