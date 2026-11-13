#ifndef KPENGINE_RUNTIME_SETTINGS_EDITOR_PRESENTATION_SETTINGS_H
#define KPENGINE_RUNTIME_SETTINGS_EDITOR_PRESENTATION_SETTINGS_H

#include "i_settings_provider.h"
#include "settings_registry.h"

#include <array>
#include <mutex>

namespace kpengine::settings
{
    inline constexpr char kEditorAppearanceSection[] = "editor.appearance";

    struct EditorPresentationSettingsSnapshot
    {
        std::array<float, 4> background_color{0.0352941f, 0.0431373f,
                                               0.0784314f, 1.0f};
        std::array<std::array<float, 4>, 5> log_colors{{
            {{0.8431373f, 0.9764706f, 1.0f, 1.0f}},
            {{0.2235294f, 1.0f, 0.5333334f, 1.0f}},
            {{0.0f, 0.8980392f, 1.0f, 1.0f}},
            {{1.0f, 0.3019608f, 0.5529412f, 1.0f}},
            {{1.0f, 0.3019608f, 0.5529412f, 1.0f}},
        }};
        std::uint64_t revision = 0;
    };

    SettingsResult RegisterEditorPresentationSettings(SettingsRegistry &registry);

    class EditorPresentationSettingsProvider final : public ISettingsProvider
    {
    public:
        void Initialize(const SettingsResolvedSnapshot &resolved);
        EditorPresentationSettingsSnapshot Snapshot() const;
        void Apply(const SettingsApplyRequest &request,
                   SettingsCompletionHandle completion) override;

    private:
        mutable std::mutex mutex_;
        EditorPresentationSettingsSnapshot snapshot_;
    };
}

#endif
