#ifndef KPENGINE_RUNTIME_RENDER_SETTINGS_COMMANDS_COMMANDS_H
#define KPENGINE_RUNTIME_RENDER_SETTINGS_COMMANDS_COMMANDS_H

#include "command/command_declaration.h"
#include "engine/runtime/render_settings_commands.commands.generated.h"

KP_COMMAND(HeightFogSettings,
    Name("render.height_fog_settings"), Provider("RenderSettings"),
    Description("Set raster exponential height fog"),
    Category(Render), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(RenderSystem),
    Arguments(
        Arg(enabled, Boolean, Required), Arg(affect_sky, Boolean, Required),
        Arg(density, Float, Required), Arg(reference_height, Float, Required),
        Arg(height_falloff, Float, Required), Arg(max_distance, Float, Required),
        Arg(red, Float, Required), Arg(green, Float, Required), Arg(blue, Float, Required)))

#endif
