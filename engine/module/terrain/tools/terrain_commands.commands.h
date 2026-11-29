#pragma once

#include "command/command_declaration.h"
#include "engine/module/terrain/tools/terrain_commands.commands.generated.h"

KP_COMMAND(TerrainRegenerate, Name("terrain.preview.regenerate"), Provider("TerrainViewer"),
    Description("Generate and publish a seeded 256x256 terrain preview"), Category(Gameplay), Thread(Game),
    Flags(AgentAllowed, MutatesState), Registration(ProviderAttached),
    Modes("terrain-viewer"),
    Arguments(Arg(seed, UnsignedInteger, Required), Arg(lattice_size, UnsignedInteger, Required), Arg(octaves, UnsignedInteger, Required), Arg(persistence, Float, Required), Arg(lacunarity, Float, Required)))

KP_COMMAND(TerrainCancel, Name("terrain.generation.cancel"), Provider("TerrainViewer"),
    Description("Cancel in-flight Terrain generation while retaining the last committed preview"), Category(Gameplay), Thread(Game),
    Flags(AgentAllowed, MutatesState), Registration(ProviderAttached),
    Modes("terrain-viewer"),
    Arguments())

KP_COMMAND(TerrainExecution, Name("terrain.execution.control"), Provider("TerrainViewer"),
    Description("Pause, step, or resume Terrain DAG evaluation at node boundaries"), Category(Gameplay), Thread(Game),
    Flags(AgentAllowed, MutatesState), Registration(ProviderAttached),
    Modes("terrain-viewer"),
    Arguments(Arg(action, Enum, Required, Values("pause", "step", "resume"))))

KP_COMMAND(TerrainHydraulicCompare, Name("terrain.erosion.hydraulic.compare"), Provider("TerrainViewer"),
    Description("Run the CPU hydraulic erosion node on the current terrain preview"), Category(Gameplay), Thread(Game),
    Flags(AgentAllowed, MutatesState), Registration(ProviderAttached),
    Modes("terrain-viewer"),
    Arguments())

KP_COMMAND(TerrainPreviewStatus, Name("terrain.preview.status"), Provider("TerrainViewer"),
    Description("Read the current terrain generation and preview status"), Category(Gameplay), Thread(Game),
    Flags(AgentAllowed), Registration(ProviderAttached),
    Modes("terrain-viewer"),
    Arguments())

KP_COMMAND(TerrainBake, Name("terrain.bake"), Provider("TerrainViewer"),
    Description("Bake the last committed Terrain preview to native model and material assets"), Category(Gameplay), Thread(Game),
    Flags(AgentAllowed, MutatesState), Registration(ProviderAttached),
    Modes("terrain-viewer"),
    Arguments())
