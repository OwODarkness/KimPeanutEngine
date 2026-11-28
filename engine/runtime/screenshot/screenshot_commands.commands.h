#ifndef KPENGINE_RUNTIME_SCREENSHOT_SCREENSHOT_COMMANDS_COMMANDS_H
#define KPENGINE_RUNTIME_SCREENSHOT_SCREENSHOT_COMMANDS_COMMANDS_H

#include "command/command_declaration.h"
#include "engine/runtime/screenshot/screenshot_commands.commands.generated.h"

KP_COMMAND(CaptureScreenshot,
    Name("capture.screenshot"), Provider("RuntimeScreenshot"),
    Description("Capture a rendered final, engine window, or diagnostic view and export it as a PNG"),
    Category(Render), Thread(Game), Flags(AgentAllowed, LuaAllowed),
    Registration(ProviderAttached), Requires(RenderWorld),
    Arguments(
        Arg(path, String, Optional),
        Arg(view, Enum, Optional, Default("scene_color"), Values("scene_color", "linear_depth", "world_normal", "base_color", "material_params", "shadow_visibility", "spot_shadow_depth", "spot_shadow_visibility", "point_shadow_depth", "point_shadow_visibility", "selection_mask", "screen_space_ao_raw", "screen_space_ao_filtered", "motion_vectors", "fog_transmittance", "host_output", "live2d", "engine_window")),
        Arg(max_dimension, UnsignedInteger, Optional)))

KP_COMMAND(CaptureGlfwWindow,
    Name("capture.glfw_window"), Provider("RuntimeScreenshot"),
    Description("Capture the full composited GLFW window client area and export a PNG"),
    Category(Render), Thread(Game), Flags(AgentAllowed, LuaAllowed),
    Registration(ProviderAttached), Requires(Window),
    Arguments(Arg(path, String, Optional), Arg(max_dimension, UnsignedInteger, Optional)))

#endif
