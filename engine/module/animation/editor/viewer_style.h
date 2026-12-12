#pragma once

#include "editor_ui/ui_theme.h"

namespace kpengine::animation::style
{
    inline constexpr float gap = 8.0F;
    inline constexpr float padding = 14.0F;
    inline constexpr float row = 29.0F;
    inline constexpr float sidebar_breakpoint = 620.0F;
    inline constexpr float transport_breakpoint = 790.0F;
    inline constexpr editor::ui::UiColor amber{1.0F, 0.73F, 0.34F};
    inline constexpr editor::ui::UiColor ink{0.03F, 0.05F, 0.08F, 0.91F};
    inline constexpr editor::ui::UiTheme palette = [] {
        editor::ui::UiTheme t;
        t.surface = {0.066F, 0.082F, 0.104F};
        t.panel = {0.098F, 0.123F, 0.155F};
        t.raised = {0.147F, 0.183F, 0.224F};
        t.border = {0.196F, 0.262F, 0.312F};
        t.text = {0.92F, 0.95F, 0.99F};
        t.muted = {0.63F, 0.71F, 0.78F};
        t.accent = {0.35F, 0.90F, 0.81F};
        t.accent_active = {0.17F, 0.61F, 0.58F};
        t.selected = {0.067F, 0.30F, 0.31F};
        t.selected_hovered = {0.09F, 0.40F, 0.39F};
        t.error = {1.0F, 0.54F, 0.49F};
        t.window_padding_x = padding;
        t.window_padding_y = 12;
        t.frame_padding_x = 9;
        t.frame_padding_y = 7;
        t.frame_rounding = 5;
        t.item_spacing_x = gap;
        t.item_spacing_y = gap;
        t.window_rounding = 0;
        t.window_border_size = 0;
        return t;
    }();
}
