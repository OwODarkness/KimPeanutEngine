#ifndef KPENGINE_MODULE_AUDIO_AUDIO_PLAYER_COMMANDS_COMMANDS_H
#define KPENGINE_MODULE_AUDIO_AUDIO_PLAYER_COMMANDS_COMMANDS_H

#include "command/command_declaration.h"
#include "engine/module/audio/audio_player_commands.commands.generated.h"

KP_COMMAND(AudioImportFile, Name("audio.queue.import_file"), Provider("AudioPlayer"),
    Description("Import a local WAV, MP3, or FLAC file; optionally attach an SRT, WebVTT, or LRC subtitle"),
    Category(Engine), Thread(Game), Flags(AgentAllowed, MutatesState), Modes("audio-player"),
    Registration(ProviderAttached), Arguments(Arg(path, String, Required), Arg(subtitle, String, Optional)))
KP_COMMAND(AudioImportFolder, Name("audio.queue.import_folder"), Provider("AudioPlayer"),
    Description("Queue supported audio files from one folder"), Category(Engine), Thread(Game),
    Flags(AgentAllowed, MutatesState), Modes("audio-player"), Registration(ProviderAttached),
    Arguments(Arg(path, String, Required)))
KP_COMMAND(AudioPlay, Name("audio.play"), Provider("AudioPlayer"), Description("Start or resume the selected track"), Category(Engine), Thread(Game), Flags(AgentAllowed, MutatesState), Modes("audio-player"), Registration(ProviderAttached), Arguments())
KP_COMMAND(AudioToggle, Name("audio.toggle"), Provider("AudioPlayer"), Description("Toggle play and pause for the selected track"), Category(Engine), Thread(Game), Flags(AgentAllowed, MutatesState), Modes("audio-player"), Registration(ProviderAttached), Arguments())
KP_COMMAND(AudioPause, Name("audio.pause"), Provider("AudioPlayer"), Description("Pause the selected track"), Category(Engine), Thread(Game), Flags(AgentAllowed, MutatesState), Modes("audio-player"), Registration(ProviderAttached), Arguments())
KP_COMMAND(AudioStop, Name("audio.stop"), Provider("AudioPlayer"), Description("Stop the selected track"), Category(Engine), Thread(Game), Flags(AgentAllowed, MutatesState), Modes("audio-player"), Registration(ProviderAttached), Arguments())
KP_COMMAND(AudioNext, Name("audio.next"), Provider("AudioPlayer"), Description("Select and play the next queued track"), Category(Engine), Thread(Game), Flags(AgentAllowed, MutatesState), Modes("audio-player"), Registration(ProviderAttached), Arguments())
KP_COMMAND(AudioPrevious, Name("audio.previous"), Provider("AudioPlayer"), Description("Replay or select the previous queued track"), Category(Engine), Thread(Game), Flags(AgentAllowed, MutatesState), Modes("audio-player"), Registration(ProviderAttached), Arguments())
KP_COMMAND(AudioRemoveSelected, Name("audio.queue.remove_selected"), Provider("AudioPlayer"), Description("Remove the selected item from the session queue"), Category(Engine), Thread(Game), Flags(AgentAllowed, MutatesState), Modes("audio-player"), Registration(ProviderAttached), Arguments())
KP_COMMAND(AudioSelect, Name("audio.queue.select"), Provider("AudioPlayer"), Description("Select a queued track by stable queue ID"), Category(Engine), Thread(Game), Flags(AgentAllowed, MutatesState), Modes("audio-player"), Registration(ProviderAttached), Arguments(Arg(track_id, UnsignedInteger, Required)))
KP_COMMAND(AudioSeek, Name("audio.seek"), Provider("AudioPlayer"), Description("Seek the active buffered track in seconds"), Category(Engine), Thread(Game), Flags(AgentAllowed, MutatesState), Modes("audio-player"), Registration(ProviderAttached), Arguments(Arg(seconds, Float, Required)))
KP_COMMAND(AudioSpeed, Name("audio.speed.set"), Provider("AudioPlayer"), Description("Set playback speed from 0.5x to 2.0x"), Category(Engine), Thread(Game), Flags(AgentAllowed, MutatesState), Modes("audio-player"), Registration(ProviderAttached), Arguments(Arg(value, Float, Required)))
KP_COMMAND(AudioVolume, Name("audio.volume.set"), Provider("AudioPlayer"), Description("Set selected-track volume from 0 to 1"), Category(Engine), Thread(Game), Flags(AgentAllowed, MutatesState), Modes("audio-player"), Registration(ProviderAttached), Arguments(Arg(value, Float, Required)))
KP_COMMAND(AudioMute, Name("audio.mute.set"), Provider("AudioPlayer"), Description("Mute or unmute selected-track output"), Category(Engine), Thread(Game), Flags(AgentAllowed, MutatesState), Modes("audio-player"), Registration(ProviderAttached), Arguments(Arg(enabled, Boolean, Required)))
KP_COMMAND(AudioLoop, Name("audio.loop.set"), Provider("AudioPlayer"), Description("Loop only the selected track"), Category(Engine), Thread(Game), Flags(AgentAllowed, MutatesState), Modes("audio-player"), Registration(ProviderAttached), Arguments(Arg(enabled, Boolean, Required)))
KP_COMMAND(AudioShuffle, Name("audio.queue.shuffle.set"), Provider("AudioPlayer"), Description("Enable or disable queue shuffle"), Category(Engine), Thread(Game), Flags(AgentAllowed, MutatesState), Modes("audio-player"), Registration(ProviderAttached), Arguments(Arg(enabled, Boolean, Required)))
KP_COMMAND(AudioClear, Name("audio.queue.clear"), Provider("AudioPlayer"), Description("Stop playback and clear the session queue"), Category(Engine), Thread(Game), Flags(AgentAllowed, MutatesState, Destructive), Modes("audio-player"), Registration(ProviderAttached), Arguments())
KP_COMMAND(AudioStatus, Name("audio.status"), Provider("AudioPlayer"), Description("Read selected track, queue, and playback state"), Category(Engine), Thread(Immediate), Flags(AgentAllowed), Modes("audio-player"), Registration(ProviderAttached), Arguments())

#endif
