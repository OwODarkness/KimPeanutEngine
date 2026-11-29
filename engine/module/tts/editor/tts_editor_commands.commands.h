#ifndef KPENGINE_MODULE_TTS_EDITOR_TTS_EDITOR_COMMANDS_COMMANDS_H
#define KPENGINE_MODULE_TTS_EDITOR_TTS_EDITOR_COMMANDS_COMMANDS_H

#include "command/command_declaration.h"
#include "engine/module/tts/editor/tts_editor_commands.commands.generated.h"

KP_COMMAND(TtsStatus, Name("tts.status"), Provider("TtsEditor"),
    Description("Read TTS job and playback state"), Category(Engine), Thread(Immediate),
    Flags(AgentAllowed), Modes("tts"), Registration(ProviderAttached), Arguments())
KP_COMMAND(TtsGenerate, Name("tts.generate"), Provider("TtsEditor"),
    Description("Queue speech for the configured voice"), Category(Engine), Thread(Game),
    Flags(AgentAllowed, MutatesState), Modes("tts"), Registration(ProviderAttached),
    Arguments(Arg(text, String, Required)))
KP_COMMAND(TtsSettings, Name("tts.settings.query"), Provider("TtsEditor"),
    Description("Inspect configured TTS connection and voice selection"), Category(Engine),
    Thread(Immediate), Flags(AgentAllowed), Modes("tts"), Registration(ProviderAttached), Arguments())
KP_COMMAND(TtsCancel, Name("tts.job.cancel"), Provider("TtsEditor"),
    Description("Cancel the selected speech job"), Category(Engine), Thread(Game),
    Flags(AgentAllowed, MutatesState), Modes("tts"), Registration(ProviderAttached), Arguments())
KP_COMMAND(TtsImport, Name("tts.dialog.import"), Provider("TtsEditor"),
    Description("Import and own a local PCM16 WAV"), Category(Engine), Thread(Game),
    Flags(AgentAllowed, MutatesState), Modes("tts"), Registration(ProviderAttached),
    Arguments(Arg(path, String, Required)))
KP_COMMAND(TtsDuplicate, Name("tts.dialog.duplicate"), Provider("TtsEditor"),
    Description("Duplicate the selected saved dialog"), Category(Engine), Thread(Game),
    Flags(AgentAllowed, MutatesState), Modes("tts"), Registration(ProviderAttached), Arguments())
KP_COMMAND(TtsDelete, Name("tts.dialog.delete"), Provider("TtsEditor"),
    Description("Delete the selected saved dialog"), Category(Engine), Thread(Game),
    Flags(AgentAllowed, MutatesState), Modes("tts"), Registration(ProviderAttached), Arguments())
KP_COMMAND(TtsExport, Name("tts.dialog.export"), Provider("TtsEditor"),
    Description("Export the selected saved dialog as WAV"), Category(Engine), Thread(Game),
    Flags(AgentAllowed, MutatesState), Modes("tts"), Registration(ProviderAttached),
    Arguments(Arg(basename, String, Required)))

#endif
