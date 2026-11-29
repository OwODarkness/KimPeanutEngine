#pragma once
#include "command/command_declaration.h"
#include "engine/runtime/render/command/pipeline_workflow_commands.commands.generated.h"

KP_COMMAND(PipelineCatalog,
    Name("render.pipeline.catalog"), Provider("PipelineWorkflow"),
    Description("Read static native pass contracts and ABI without GPU factories"), Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(PipelineWorkflow),
    Arguments(Arg(request_json, String, Optional, Default("{}"))))

KP_COMMAND(PipelineIndex,
    Name("render.pipeline.index"), Provider("PipelineWorkflow"),
    Description("Refresh the configured pipeline source and reverse consumer index"), Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(PipelineWorkflow),
    Arguments(Arg(request_json, String, Optional, Default("{}"))))

KP_COMMAND(PipelineDescribe,
    Name("render.pipeline.describe"), Provider("PipelineWorkflow"),
    Description("Locate a component or qualified leaf and describe its public editing interface"), Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(PipelineWorkflow),
    Arguments(Arg(request_json, String, Optional, Default("{}"))))

KP_COMMAND(PipelineConsumers,
    Name("render.pipeline.consumers"), Provider("PipelineWorkflow"),
    Description("Discover known root consumers within the configured source coverage"), Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(PipelineWorkflow),
    Arguments(Arg(request_json, String, Optional, Default("{}"))))

KP_COMMAND(PipelineImpact,
    Name("render.pipeline.impact"), Provider("PipelineWorkflow"),
    Description("Classify an immutable candidate against its described base revision"), Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(PipelineWorkflow),
    Arguments(Arg(request_json, String, Optional, Default("{}"))))

KP_COMMAND(PipelineValidate,
    Name("render.pipeline.validate"), Provider("PipelineWorkflow"),
    Description("Queue bounded full graph validation after local composition checks"), Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(PipelineWorkflow),
    Arguments(Arg(request_json, String, Optional, Default("{}"))))

KP_COMMAND(PipelineStatus,
    Name("render.pipeline.status"), Provider("PipelineWorkflow"),
    Description("Poll the exact immutable candidate validation ticket"), Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(PipelineWorkflow),
    Arguments(Arg(request_json, String, Optional, Default("{}"))))

KP_COMMAND(PipelineRecipes,
    Name("render.pipeline.recipes"), Provider("PipelineWorkflow"),
    Description("List reproducible focused CPU recipes and GPU transaction prerequisites"), Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(PipelineWorkflow),
    Arguments(Arg(request_json, String, Optional, Default("{}"))))

KP_COMMAND(PipelineTest,
    Name("render.pipeline.test"), Provider("PipelineWorkflow"),
    Description("Check a CPU recipe or queue a bounded isolated GPU trial with automatic restoration"), Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(PipelineWorkflow),
    Arguments(Arg(request_json, String, Optional, Default("{}"))))

KP_COMMAND(PipelineDiscard,
    Name("render.pipeline.discard"), Provider("PipelineWorkflow"),
    Description("Discard an isolated CPU candidate without touching the active renderer"), Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(PipelineWorkflow),
    Arguments(Arg(request_json, String, Optional, Default("{}"))))

KP_COMMAND(PipelineActivate,
    Name("render.pipeline.activate"), Provider("PipelineWorkflow"),
    Description("Queue a validated immutable candidate for isolated frame-boundary activation"), Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(PipelineWorkflow),
    Arguments(Arg(request_json, String, Optional, Default("{}"))))

KP_COMMAND(PipelineRollback,
    Name("render.pipeline.rollback"), Provider("PipelineWorkflow"),
    Description("Restore the retained coherent renderer generation at a safe frame boundary"), Category(Render), Thread(Immediate), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(PipelineWorkflow),
    Arguments(Arg(request_json, String, Optional, Default("{}"))))
