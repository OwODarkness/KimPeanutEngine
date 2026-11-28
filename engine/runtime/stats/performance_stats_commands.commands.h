#ifndef KPENGINE_RUNTIME_STATS_PERFORMANCE_STATS_COMMANDS_COMMANDS_H
#define KPENGINE_RUNTIME_STATS_PERFORMANCE_STATS_COMMANDS_COMMANDS_H

#include "command/command_declaration.h"
#include "engine/runtime/stats/performance_stats_commands.commands.generated.h"

KP_COMMAND(GpuStats,
    Name("gpu-stats"), Provider("RuntimePerformanceStats"),
    Description("Return GPU performance statistics"),
    Category(Render), Thread(Game), Flags(AgentAllowed, LuaAllowed),
    Registration(ProviderAttached), Requires(RenderDevice),
    Arguments(Arg(json, Boolean, Optional, Default(false))))

KP_COMMAND(CpuStats,
    Name("cpu-stats"), Provider("RuntimePerformanceStats"),
    Description("Return CPU performance statistics"),
    Category(Render), Thread(Game), Flags(AgentAllowed, LuaAllowed),
    Registration(ProviderAttached),
    Arguments(Arg(json, Boolean, Optional, Default(false))))

KP_COMMAND(CombinedStats,
    Name("stats"), Provider("RuntimePerformanceStats"),
    Description("Return combined CPU and GPU statistics"),
    Category(Render), Thread(Game), Flags(AgentAllowed, LuaAllowed),
    Registration(ProviderAttached), Requires(RenderDevice),
    Arguments(Arg(json, Boolean, Optional, Default(false))))

#endif
