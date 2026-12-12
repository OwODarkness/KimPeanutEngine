#include "viewer_ui.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <utility>

#include "editor_ui/ui_backend.h"
#include "module/animation/viewer_state.h"
#include "viewer_style.h"

namespace kpengine::animation
{
    namespace
    {
        using namespace editor::ui;
        using Kind = UiCanvasPrimitiveKind;

        std::string Seconds(float value)
        {
            char buffer[48]{};
            std::snprintf(buffer, sizeof(buffer), "%.3f s", value);
            return buffer;
        }

        void ClipPicker(UiContext &ui, ViewerState &state, float width)
        {
            std::vector<UiChoice> choices{{"reference", "Reference pose", std::int64_t{-1}}};
            const auto &clips = state.model->clips;
            choices.reserve(clips.size() + 1);
            for (std::size_t i = 0; i < clips.size(); ++i)
            {
                const auto number = std::to_string(i + 1);
                choices.push_back({number, number + "   " + (clips[i].name.empty() ? "Clip" : clips[i].name),
                                   static_cast<std::int64_t>(i)});
            }
            const auto result = ui.Combo<std::int64_t>(
                {.id = "animation.clip", .label = "Clip", .width = width, .show_label = false},
                state.clip, std::move(choices));
            if (result.changed) state.SelectClip(static_cast<int>(result.value));
        }

        void Transport(UiContext &ui, ViewerState &state, float duration)
        {
            const bool playable = duration > 0;
            constexpr auto reason = "Choose a clip with a positive duration.";
            if (ui.Button({.id = "animation.toggle", .label = state.playing ? "Pause" : "Play",
                           .enabled = playable, .disabled_reason = reason, .width = 72,
                           .height = style::row, .emphasized = true}).activated)
            {
                if (!state.playing && state.time >= duration) state.time = 0;
                state.playing = !state.playing;
            }
            ui.SameLine();
            if (ui.Button({.id = "animation.stop", .label = "Stop", .enabled = playable,
                           .disabled_reason = reason, .width = 58, .height = style::row}).activated)
            {
                state.playing = false;
                state.time = 0;
            }
            ui.SameLine();
            const auto loop = ui.Checkbox({.id = "animation.loop", .label = "Loop"}, state.loop);
            if (loop.changed) state.loop = loop.value;
            ui.SameLine();
            const auto speed = ui.Combo<double>(
                {.id = "animation.speed", .label = "Speed", .width = 88, .show_label = false},
                state.speed, {{"quarter", "0.25x", 0.25}, {"half", "0.5x", 0.5}, {"normal", "1.0x", 1.0},
                              {"fast", "1.5x", 1.5}, {"double", "2.0x", 2.0}});
            if (speed.changed) state.speed = static_cast<float>(speed.value);
        }

        void TimeReadout(UiContext &ui, ViewerState &state, float duration)
        {
            if (duration <= 0)
            {
                ui.Text(state.model->clips.empty() ? "No clips in this file" :
                        state.clip < 0 ? "Reference pose" : "Single frame", UiTextRole::Muted);
                return;
            }
            const auto edit = ui.NumericInput<double>(
                {.id = "animation.seconds", .label = "Time in seconds", .width = 84, .show_label = false},
                state.time, {}, {}, 0.01);
            if (edit.changed)
            {
                state.time = std::clamp(static_cast<float>(edit.value), 0.F, duration);
                state.playing = false;
            }
            ui.SameLine();
            ui.Text("/  " + Seconds(duration), UiTextRole::Muted);
        }

        std::vector<UiCanvasPrimitive> Ruler(const UiCanvasResult &input, float width, float time,
                                              float duration)
        {
            const auto &color = style::palette;
            const int major = std::clamp(static_cast<int>(width / 125), 2, 16);
            std::vector<UiCanvasPrimitive> out;
            out.reserve(major * 6 + 9);
            out.push_back({.kind = Kind::FilledRect, .first = {0, .11F}, .second = {1, .23F},
                           .color = color.raised});
            const float playhead = std::clamp(time / duration, 0.F, 1.F);
            out.push_back({.kind = Kind::FilledRect, .first = {0, .11F}, .second = {playhead, .23F},
                           .color = color.accent_active});
            for (int i = 0; i <= major * 5; ++i)
            {
                const float x = static_cast<float>(i) / (major * 5);
                const bool labeled = i % 5 == 0;
                out.push_back({.kind = Kind::Line, .first = {x, .28F},
                               .second = {x, labeled ? .54F : .40F},
                               .color = labeled ? color.muted : color.border});
                if (labeled)
                    out.push_back({.kind = Kind::Text, .first = {x, .64F}, .color = color.muted,
                                   .text = Seconds(x * duration),
                                   .text_anchor = {x == 0 || x == 1 ? x : .5F, 0}, .text_scale = .87F});
            }
            if (input.hovered && !input.dragging)
            {
                const auto x = input.normalized_pointer.x;
                out.push_back({.kind = Kind::Line, .first = {x, 0}, .second = {x, .54F}, .color = color.text});
            }
            const float tick = 6.F / width;
            out.push_back({.kind = Kind::Triangle, .first = {playhead - tick, 0},
                           .second = {playhead + tick, 0}, .color = style::amber, .third = {playhead, .24F}});
            out.push_back({.kind = Kind::Line, .first = {playhead, .1F}, .second = {playhead, .58F},
                           .color = style::amber, .thickness = 2});
            return out;
        }
    }

    void ViewerUI::DrawTimeline(UiContext &ui, ViewerState &state)
    {
        if (!state.model)
        {
            ui.Section("Playback");
            ui.Text("Open a rig to inspect its clips.", UiTextRole::Muted);
            return;
        }
        const float width = ui.Viewport().logical_extent.x - 2 * style::padding;
        const bool stack = ui.Viewport().logical_extent.x < style::transport_breakpoint;
        const float clip_width = std::clamp(width - (stack ? 204.F : 552.F), 72.F, 380.F);
        ClipPicker(ui, state, clip_width);
        const auto &clips = state.model->clips;
        const float duration = state.clip >= 0 && static_cast<std::size_t>(state.clip) < clips.size()
                                   ? clips[state.clip].duration : 0.F;
        ui.SameLine();
        if (stack) TimeReadout(ui, state, duration);
        Transport(ui, state, duration);
        if (!stack)
        {
            ui.SameLine();
            ui.RightAlignNextItem(184);
            TimeReadout(ui, state, duration);
        }
        if (duration <= 0 || width <= 1) return;
        ui.CanvasInteractive({.id = "animation.ruler", .label = "Seek", .unit = "s",
                              .semantic_value = static_cast<double>(state.time), .semantic_minimum = 0.0,
                              .semantic_maximum = static_cast<double>(duration),
                              .semantic_actions = {UiActionKind::Edit}},
                             {width, 44}, [&](const UiCanvasResult &input) {
            if (input.pressed)
            {
                initial_time_ = state.time;
                was_playing_ = state.playing;
                scrubbing_ = true;
            }
            if (scrubbing_ && input.dragging)
            {
                state.time = input.normalized_pointer.x * duration;
                state.playing = false;
            }
            if (scrubbing_ && input.cancelled)
            {
                state.time = std::min(initial_time_, duration);
                state.playing = was_playing_;
            }
            if (input.released || input.cancelled) scrubbing_ = false;
            return Ruler(input, width, state.time, duration);
        });
    }
}
