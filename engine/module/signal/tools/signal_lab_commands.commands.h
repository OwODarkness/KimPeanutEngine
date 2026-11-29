#ifndef KPENGINE_MODULE_SIGNAL_TOOLS_SIGNAL_LAB_COMMANDS_COMMANDS_H
#define KPENGINE_MODULE_SIGNAL_TOOLS_SIGNAL_LAB_COMMANDS_COMMANDS_H

#include "command/command_declaration.h"
#include "engine/module/signal/tools/signal_lab_commands.commands.generated.h"

KP_COMMAND(SignalRun, Name("signal.acquisition.run"), Provider("SignalLab"),
    Description("Start simulated acquisition"), Category(Engine), Thread(Game),
    Flags(AgentAllowed, MutatesState), Modes("signal-lab"), Registration(ProviderAttached), Arguments())
KP_COMMAND(SignalPause, Name("signal.acquisition.pause"), Provider("SignalLab"),
    Description("Pause without clearing acquisition state"), Category(Engine), Thread(Game),
    Flags(AgentAllowed, MutatesState), Modes("signal-lab"), Registration(ProviderAttached), Arguments())
KP_COMMAND(SignalReset, Name("signal.acquisition.reset"), Provider("SignalLab"),
    Description("Clear sample history and reset source phase"), Category(Engine), Thread(Game),
    Flags(AgentAllowed, MutatesState), Modes("signal-lab"), Registration(ProviderAttached), Arguments())
KP_COMMAND(SignalStep, Name("signal.acquisition.step"), Provider("SignalLab"),
    Description("Generate one 256-sample block while paused"), Category(Engine), Thread(Game),
    Flags(AgentAllowed, MutatesState), Modes("signal-lab"), Registration(ProviderAttached), Arguments())
KP_COMMAND(SignalArm, Name("signal.trigger.arm"), Provider("SignalLab"),
    Description("Re-arm a Single trigger capture"), Category(Engine), Thread(Game),
    Flags(AgentAllowed, MutatesState), Modes("signal-lab"), Registration(ProviderAttached), Arguments())
KP_COMMAND(SignalConfigure, Name("signal.source.configure"), Provider("SignalLab"),
    Description("Set simulated waveform, harmonic level and noise RMS"), Category(Engine), Thread(Game),
    Flags(AgentAllowed, MutatesState), Modes("signal-lab"), Registration(ProviderAttached),
    Arguments(Arg(waveform, Enum, Required, Values("sine", "cosine", "square", "constant")),
        Arg(sample_rate_hz, Float, Required), Arg(frequency_hz, Float, Required),
        Arg(amplitude, Float, Required), Arg(phase_degrees, Float, Required), Arg(offset, Float, Required),
        Arg(harmonic_distortion, Float, Optional), Arg(noise_rms, Float, Optional),
        Arg(seed, UnsignedInteger, Optional)))
KP_COMMAND(SignalStatus, Name("signal.status"), Provider("SignalLab"),
    Description("Read sample position, current capture and measured values"),
    Category(Engine), Thread(Immediate), Flags(AgentAllowed), Modes("signal-lab"),
    Registration(ProviderAttached), Arguments())

#endif
