#ifndef KPENGINE_EDITOR_SETTINGS_H
#define KPENGINE_EDITOR_SETTINGS_H

#include <array>
#include <string>

#include "editor/ui/api/editor_ui/ui_color.h"
#include "log/log_entry.h"

namespace kpengine::editor
{
    // RGBA color (0..1). Plain floats keep the parser and its tests imgui-free.
    struct EditorLogColor
    {
        float r = 1.f;
        float g = 1.f;
        float b = 1.f;
        float a = 1.f;
    };

    // One color per program::LogLevel (Debug..Fatal); index with static_cast<size_t>(level).
    using LogLevelColorTable = std::array<EditorLogColor, 5>;

    struct EditorSettings
    {
        int version = 1;
        // Matches the Codex-inspired editor surface (#090b14).
        ui::UiColor background_color{0.0352941f, 0.0431373f, 0.0784314f, 1.f};
        LogLevelColorTable log_colors;
    };

    // The hard-coded colors the log window used to switch on; the fallback when
    // settings.json omits a level or can't be read.
    LogLevelColorTable DefaultLogColors();

    // Reads the legacy config/settings.json format for migration. Throws
    // std::runtime_error when unavailable and propagates nlohmann parse
    // errors on malformed JSON; malformed colors retain their defaults and unknown
    // "log_colors" entries are ignored with a warning.
    EditorSettings ReadEditorSettings(const std::string &path);
}

#endif // KPENGINE_EDITOR_SETTINGS_H
