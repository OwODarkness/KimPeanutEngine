#pragma once

#include "command/command_declaration.h"
#include "engine/runtime/render/command/render_graph_commands.commands.generated.h"

KP_COMMAND(GraphSnapshot,
    Name("render.graph.snapshot"), Provider("RenderGraphInspection"),
    Description("Pin or page one immutable graph observation"),
    Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(RenderSystem), Arguments(Arg(pass_id, String, Optional, Default("")), Arg(outcome, Enum, Optional, Default("executed"), Values("executed", "reused", "failed", "skipped_dependency", "skipped_external")), Arg(kind, Enum, Optional, Default("latest"), Values("latest", "last_failure")), Arg(token, String, Optional, Default("")), Arg(offset, UnsignedInteger, Optional, Default(0)), Arg(limit, UnsignedInteger, Optional, Default(32))))

KP_COMMAND(GraphPass,
    Name("render.graph.pass"), Provider("RenderGraphInspection"),
    Description("Inspect a pass instance and its discovered measurements in a pinned graph frame"),
    Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(RenderSystem), Arguments(Arg(token, String, Required), Arg(id, String, Required)))

KP_COMMAND(GraphResource,
    Name("render.graph.resource"), Provider("RenderGraphInspection"),
    Description("Inspect or page logical resource versions and physical storage provenance"),
    Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(RenderSystem), Arguments(Arg(token, String, Required), Arg(id, String, Optional, Default("")), Arg(offset, UnsignedInteger, Optional, Default(0)), Arg(limit, UnsignedInteger, Optional, Default(32))))

KP_COMMAND(GraphExplain,
    Name("render.graph.explain"), Provider("RenderGraphInspection"),
    Description("Explain pass liveness, outcome and dependency witnesses in a pinned graph frame"),
    Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(RenderSystem), Arguments(Arg(token, String, Required), Arg(id, String, Required)))

KP_COMMAND(GraphDiff,
    Name("render.graph.diff"), Provider("RenderGraphInspection"),
    Description("Compare pass definitions between two retained graph snapshots"),
    Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(RenderSystem), Arguments(Arg(token, String, Required), Arg(other_token, String, Required), Arg(offset, UnsignedInteger, Optional, Default(0)), Arg(limit, UnsignedInteger, Optional, Default(32))))

KP_COMMAND(GraphCapabilities,
    Name("render.graph.capabilities"), Provider("RenderGraphInspection"),
    Description("Discover graph observation schema, budgets and unsupported editing capabilities"),
    Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(RenderSystem), Arguments())
