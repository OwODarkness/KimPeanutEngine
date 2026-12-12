#ifndef KPENGINE_RUNTIME_GAMEPLAY_COMMAND_GAMEPLAY_COMMANDS_COMMANDS_H
#define KPENGINE_RUNTIME_GAMEPLAY_COMMAND_GAMEPLAY_COMMANDS_COMMANDS_H

#include "command/command_declaration.h"
#include "engine/runtime/gameplay_command/gameplay_commands.commands.generated.h"

KP_COMMAND(ActorList,
    Name("actor.list"), Provider("RuntimeGameplay"),
    Description("List live Actors by generational handle"),
    Category(Gameplay), Thread(Game), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(GameplayWorld),
    Arguments(
        Arg(offset, UnsignedInteger, Optional, Default(0)),
        Arg(limit, UnsignedInteger, Optional, Default(32)),
        Arg(name_contains, String, Optional, Default(""))))

KP_COMMAND(ActorQuery,
    Name("actor.query"), Provider("RuntimeGameplay"),
    Description("Query one Actor and its root transform by handle"),
    Category(Gameplay), Thread(Game), Flags(AgentAllowed),
    Registration(ProviderAttached), Requires(GameplayWorld),
    Arguments(Arg(id, UnsignedInteger, Required), Arg(generation, UnsignedInteger, Required)))

KP_COMMAND(ParticleRestart,
    Name("actor.particle.restart"), Provider("RuntimeGameplay"),
    Description("Restart a particle emitter and optionally hold a tick from 0 to 3600"),
    Category(Gameplay), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(GameplayWorld),
    Arguments(Arg(id, UnsignedInteger, Required), Arg(generation, UnsignedInteger, Required),
              Arg(hold_tick, UnsignedInteger, Optional)))

KP_COMMAND(ActorControl,
    Name("actor.transform.set"), Provider("RuntimeGameplay"),
    Description("Set an Actor root component's local position and rotation"),
    Category(Gameplay), Thread(Game), Flags(AgentAllowed, MutatesState),
    Registration(ProviderAttached), Requires(GameplayWorld),
    Arguments(
        Arg(id, UnsignedInteger, Required), Arg(generation, UnsignedInteger, Required),
        Arg(local_position_x, Float, Required), Arg(local_position_y, Float, Required),
        Arg(local_position_z, Float, Required), Arg(local_pitch, Float, Required),
        Arg(local_yaw, Float, Required), Arg(local_roll, Float, Required)))

#endif
