#ifndef KPENGINE_EDITOR_STARTUP_LOADING_VIEW_H
#define KPENGINE_EDITOR_STARTUP_LOADING_VIEW_H

#include <array>
#include <chrono>
#include <cstdint>

#include "editor/startup/startup_loading_view_model.h"
#include "editor_ui/ui_types.h"

namespace kpengine::editor::ui
{
    class UiContext;
}

namespace kpengine::editor::startup
{
    class StartupLoadingView final
    {
    public:
        StartupLoadingView();
        ~StartupLoadingView();
        StartupLoadingView(const StartupLoadingView &) = delete;
        StartupLoadingView &operator=(const StartupLoadingView &) = delete;

        void Draw(ui::UiContext &context, const EditorLoadingViewModel &model,
                  bool glow_enabled);

    private:
        void LoadLogo();

        std::array<ui::UiColor, 56U * 56U> logo_pixels_{};
        bool has_logo_ = false;
        std::chrono::steady_clock::time_point started_at_;
    };
}

#endif
