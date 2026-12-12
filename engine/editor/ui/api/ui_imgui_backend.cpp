#include "ui_imgui_inline_backend_internal.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <stdexcept>
#include <bit>
#include <cstdint>
#include <type_traits>
#include <algorithm>
#include <array>
#include <cstdio>
#include <limits>
#include <unordered_map>

#include "../editor_ui_glow.h"

namespace kpengine::editor::ui
{
    namespace
    {
        ImGuiDataType DataType(const UiValue &value)
        {
            if (std::holds_alternative<std::int64_t>(value)) return ImGuiDataType_S64;
            if (std::holds_alternative<std::uint64_t>(value)) return ImGuiDataType_U64;
            if (std::holds_alternative<double>(value)) return ImGuiDataType_Double;
            throw std::invalid_argument("value is not numeric");
        }

        float WidgetSpeed(const std::optional<UiValue> &step)
        {
            if (!step.has_value()) return 0.0F;
            return std::visit([](const auto &value) -> float
            {
                using ValueType = std::decay_t<decltype(value)>;
                if constexpr (std::is_arithmetic_v<ValueType>)
                    return static_cast<float>(value);
                return 0.0F;
            }, *step);
        }

        ImVec4 Color(const UiColor color)
        {
            return {color.r, color.g, color.b, color.a};
        }

        bool HasKeyboardFocus()
        {
            return !ImGui::GetIO().AppFocusLost &&
                   ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows | ImGuiFocusedFlags_NoPopupHierarchy) &&
                   !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
        }

        struct TextInputCallbackState
        {
            const UiControl *control = nullptr;
            bool complete = false;
            bool replaced = false;
        };

        int HandleTextInputCallback(ImGuiInputTextCallbackData *data)
        {
            auto *const state = static_cast<TextInputCallbackState *>(data->UserData);
            if (state == nullptr || state->control == nullptr ||
                !state->control->text_input_handler)
                return 0;

            UiTextInputEvent event{};
            if (data->EventFlag == ImGuiInputTextFlags_CallbackCompletion ||
                (state->complete && data->EventFlag == ImGuiInputTextFlags_CallbackAlways))
                event = UiTextInputEvent::Complete;
            else if (data->EventFlag == ImGuiInputTextFlags_CallbackHistory)
                event = data->EventKey == ImGuiKey_UpArrow
                    ? UiTextInputEvent::HistoryPrevious : UiTextInputEvent::HistoryNext;
            else
                event = UiTextInputEvent::Edited;

            const UiTextInputRequest request{event,
                std::string_view{data->Buf, static_cast<std::size_t>(data->BufTextLen)},
                static_cast<std::size_t>(std::max(0, data->CursorPos)),
                static_cast<std::size_t>(std::max(0, data->SelectionStart)),
                static_cast<std::size_t>(std::max(0, data->SelectionEnd))};
            const auto replacement = state->control->text_input_handler(request);
            if (!replacement || event == UiTextInputEvent::Edited)
                return 0;

            data->DeleteChars(0, data->BufTextLen);
            const std::size_t maximum = static_cast<std::size_t>(std::max(0, data->BufSize - 1));
            const std::size_t length = std::min(maximum, replacement->text.size());
            data->InsertChars(0, replacement->text.data(), replacement->text.data() + length);
            const int text_length = data->BufTextLen;
            const auto clamp_position = [text_length](const std::size_t position)
            {
                return static_cast<int>(std::min(position,
                    static_cast<std::size_t>(std::max(0, text_length))));
            };
            data->CursorPos = clamp_position(replacement->cursor);
            data->SelectionStart = clamp_position(replacement->selection_start);
            data->SelectionEnd = clamp_position(replacement->selection_end);
            data->BufDirty = true;
            state->replaced = true;
            return 0;
        }

        struct ImGuiInlineBackend final : IUiBackend
        {
            explicit ImGuiInlineBackend(ImFont *code_font,
                                        UiImageDrawCallback draw_image) noexcept
                : code_font_(code_font), draw_image_(std::move(draw_image)) {}

            bool Initialize(const UiViewportInfo &) override
            {
                return ImGui::GetCurrentContext() != nullptr;
            }

            void BeginFrame(const UiFrameInfo &frame) override
            {
                if (ImGui::GetCurrentContext() == nullptr)
                    throw std::logic_error("inline ImGui backend requires an active host context");
                session_ = frame.session;
                frame_ = frame.frame;
                observe_ = frame.observe;
                viewport_ = frame.viewport;
                observations_.clear();
                window_bounds_.clear();
                window_id_ = 0;
                if (ImGui::GetIO().MouseClicked[ImGuiMouseButton_Left]) title_drag_ = {};
                next_glow_region_id_ = 1;
            }

            void ApplyWindowGeometry(const UiControl &window, const UiVec2 position, const UiVec2 size)
            {
                const auto previous = window_viewports_.find(window.id);
                const bool viewport_changed = previous != window_viewports_.end() &&
                    (previous->second.logical_extent.x != viewport_.logical_extent.x ||
                     previous->second.logical_extent.y != viewport_.logical_extent.y ||
                     previous->second.logical_origin.x != viewport_.logical_origin.x ||
                     previous->second.logical_origin.y != viewport_.logical_origin.y ||
                     previous->second.framebuffer_scale.x != viewport_.framebuffer_scale.x ||
                     previous->second.framebuffer_scale.y != viewport_.framebuffer_scale.y);
                // Unsaved windows receive their restored bounds from the host on each appearance.
                const ImGuiCond restore = window.window_no_saved_settings ? ImGuiCond_Appearing : ImGuiCond_FirstUseEver;
                const ImGuiCond condition = window.fixed_geometry ? ImGuiCond_Always :
                    window.preserve_geometry ? restore :
                    previous == window_viewports_.end() || viewport_changed
                        ? ImGuiCond_Always : ImGuiCond_None;
                if (condition != ImGuiCond_None)
                {
                    ImGui::SetNextWindowPos({position.x, position.y}, condition);
                    ImGui::SetNextWindowSize({size.x, size.y}, condition);
                }
                window_viewports_.insert_or_assign(window.id, viewport_);
            }

            bool BeginWindow(const UiControl &window) override
            {
                return DrawWindow(window, nullptr);
            }

            bool BeginWindow(const UiControl &window, bool &open,
                             const UiVec2 position, const UiVec2 size) override
            {
                if (size.x > 0.0F && size.y > 0.0F)
                    ApplyWindowGeometry(window, position, size);
                return DrawWindow(window, &open);
            }

            bool BeginWindow(const UiControl &window, const UiVec2 position,
                             const UiVec2 size) override
            {
                if (size.x > 0.0F && size.y > 0.0F)
                    ApplyWindowGeometry(window, position, size);
                return DrawWindow(window, nullptr);
            }

            bool DrawWindow(const UiControl &window, bool *open)
            {
                window_id_ = window.id;
                window_lock_toggled_ = false;
                char suffix[24]{};
                std::snprintf(suffix, sizeof(suffix), "###ui_%016llx",
                              static_cast<unsigned long long>(window.id));
                const std::string internal_name = window.label + suffix;
                ImGuiWindowFlags flags = window.fixed_geometry
                    ? ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize
                    : ImGuiWindowFlags_None;
                if (window.window_no_title_bar) flags |= ImGuiWindowFlags_NoTitleBar;
                if (window.window_no_background) flags |= ImGuiWindowFlags_NoBackground;
                if (window.window_no_collapse) flags |= ImGuiWindowFlags_NoCollapse;
                if (window.window_no_saved_settings) flags |= ImGuiWindowFlags_NoSavedSettings;
                if (window.window_no_bring_to_front) flags |= ImGuiWindowFlags_NoBringToFrontOnFocus;
                // A drop preview must not take focus from the window being dragged.
                if (window.window_no_inputs)
                    flags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing;
                if (window.request_focus) ImGui::SetNextWindowFocus();
                if (window.window_padding_zero) ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
                if (window.window_no_border) ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0F);
                const bool visible = ImGui::Begin(internal_name.c_str(), open, flags);
                window_move_ = ObserveWindowMove(window);
                DrawWindowLockToggle(window);
                window_padding_open_ = window.window_padding_zero;
                window_border_open_ = window.window_no_border;
                const ImVec2 position = ImGui::GetWindowPos();
                const ImVec2 size = ImGui::GetWindowSize();
                const UiRect bounds{{position.x, position.y},
                                    {position.x + size.x, position.y + size.y}};
                window_bounds_.insert_or_assign(window.id, bounds);
                if (!observe_) return visible;
                const std::optional<UiRect> clipped_bounds = Intersect(bounds, ViewportBounds());
                UiNodeObservation observation{};
                observation.session = session_;
                observation.frame = frame_;
                observation.id = window.id;
                observation.parent = 0;
                observation.role = window.role;
                observation.label = window.label;
                observation.description = window.description;
                if (window.window_lock_toggle)
                {
                    observation.value = UiValue{window.window_locked};
                    observation.actions = window.actions;
                }
                observation.enabled = window.enabled;
                observation.disabled_reason = window.disabled_reason;
                observation.focused = ImGui::IsWindowFocused();
                observation.hovered = ImGui::IsWindowHovered();
                observation.clipped = !Contains(bounds, clipped_bounds);
                observation.bounds = bounds;
                observation.geometry = UiGeometryProvenance::ActualBackend;
                observation.visible = clipped_bounds.has_value();
                observation.clipped_bounds = clipped_bounds;
                observations_.push_back(std::move(observation));
                return visible;
            }

            void DrawWindowLockToggle(const UiControl &window)
            {
                if (!window.window_lock_toggle || window.window_no_title_bar) return;

                const ImVec2 window_position = ImGui::GetWindowPos();
                const float title_height = ImGui::GetFrameHeight();
                const ImVec2 clip_max(window_position.x + ImGui::GetWindowWidth(),
                                      window_position.y + title_height);
                ImGui::PushClipRect(window_position, clip_max, false);

                const ImVec2 content_cursor = ImGui::GetCursorScreenPos();
                const ImGuiStyle &style = ImGui::GetStyle();
                const float button_size = ImGui::GetFontSize();
                const float right_padding = style.FramePadding.x + button_size +
                                            style.ItemInnerSpacing.x;
                const ImVec2 button_position(
                    window_position.x + ImGui::GetWindowWidth() - right_padding - button_size,
                    window_position.y + style.FramePadding.y);
                const ImVec2 button_extent(button_size, button_size);
                ImGui::SetCursorScreenPos(button_position);
                window_lock_toggled_ = ImGui::Button("##window_lock", button_extent);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", window.window_locked
                        ? "Unlock (drag to a dock)" : "Lock (cannot be dragged)");

                ImDrawList *const draw = ImGui::GetWindowDrawList();
                const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
                const ImVec2 center(button_position.x + button_extent.x * 0.5f,
                                    button_position.y + button_extent.y * 0.58f);
                const float radius = button_extent.x * 0.30f;
                const float shackle_y = center.y - radius *
                    (window.window_locked ? 0.95f : 1.4f);
                draw->AddCircle({center.x, shackle_y}, radius * 0.55f, color, 0, 2.0f);
                const ImVec2 body_min(center.x - radius, center.y - radius * 0.6f);
                const ImVec2 body_max(center.x + radius, center.y + radius);
                if (window.window_locked)
                    draw->AddRectFilled(body_min, body_max, color, radius * 0.5f);
                else
                    draw->AddRect(body_min, body_max, color, radius * 0.5f, 0, 2.0f);

                ImGui::PopClipRect();
                ImGui::SetCursorScreenPos(content_cursor);
            }

            std::optional<UiRect> WindowBounds(const UiNodeId id) const noexcept override
            {
                const auto found = window_bounds_.find(id);
                return found == window_bounds_.end() ? std::nullopt :
                    std::optional<UiRect>{found->second};
            }

            bool WindowLockToggled() const noexcept override
            {
                return window_lock_toggled_;
            }

            UiWindowMove CurrentWindowMove() const noexcept override
            {
                return window_id_ ? window_move_ : UiWindowMove::None;
            }

            UiWindowMove ObserveWindowMove(const UiControl &control)
            {
                const auto &context = *ImGui::GetCurrentContext();
                const auto &io = context.IO;
                const auto *window = context.CurrentWindow;
                constexpr auto button = ImGuiMouseButton_Left;
                if (title_drag_.id != control.id && !(io.MouseClicked[button] && context.HoveredWindow == window))
                    return UiWindowMove::None;
                constexpr auto blocked = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar |
                                         ImGuiWindowFlags_NoMouseInputs;
                const bool allowed = control.enabled && !control.window_locked && !(window->Flags & blocked) &&
                    !io.AppFocusLost && ImGui::IsMousePosValid() && !ImGui::IsKeyPressed(ImGuiKey_Escape, false);

                // ImGui starts moving after this frame and clears MovingWindow before the release frame.
                if (io.MouseClicked[button])
                {
                    if (allowed && window->TitleBarRect().Contains(io.MouseClickedPos[button]))
                        title_drag_ = {control.id};
                    return UiWindowMove::None;
                }

                const bool valid = allowed && ImGui::IsWindowFocused();
                if (valid && context.MovingWindow == window && context.ActiveId == window->MoveId &&
                    io.MouseDown[button])
                {
                    title_drag_.dragging |= ImGui::IsMouseDragging(button);
                    return title_drag_.dragging ? UiWindowMove::Dragging : UiWindowMove::None;
                }
                const bool moved = title_drag_.dragging;
                title_drag_ = {};
                if (!moved) return UiWindowMove::None;
                return valid && io.MouseReleased[button] ? UiWindowMove::Released : UiWindowMove::Cancelled;
            }

            UiToolShortcuts FocusedToolShortcuts() override
            {
                const auto &io = ImGui::GetIO();
                if (io.KeyCtrl || io.KeyAlt || io.KeySuper || !HasKeyboardFocus() ||
                    !ImGui::IsKeyPressed(ImGuiKey_Tab, ImGuiInputFlags_None, ImGuiKeyOwner_NoOwner))
                    return {};

                // NewFrame starts Tab navigation before a focused text field is submitted.
                const auto &context = *ImGui::GetCurrentContext();
                if (context.NavMoveSubmitted && (context.NavMoveFlags & ImGuiNavMoveFlags_IsTabbing) &&
                    !(context.NavMoveFlags & ImGuiNavMoveFlags_FocusApi))
                    ImGui::NavMoveRequestCancel();
                ImGui::SetKeyOwner(ImGuiKey_Tab, ImGui::GetCurrentFocusScope(), ImGuiInputFlags_LockUntilRelease);
                if (!ImGui::IsWindowFocused()) ImGui::SetWindowFocus();
                return {io.KeyShift ? -1 : 1};
            }

            UiVec2 PointerPosition() const noexcept override
            {
                const ImVec2 mouse = ImGui::GetIO().MousePos;
                return {mouse.x, mouse.y};
            }

            void SetPointerCursor(const UiPointerCursor cursor) override
            {
                switch (cursor)
                {
                case UiPointerCursor::ResizeHorizontal:
                    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
                    break;
                case UiPointerCursor::ResizeVertical:
                    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
                    break;
                case UiPointerCursor::Hand:
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    break;
                case UiPointerCursor::TextInput:
                    ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
                    break;
                case UiPointerCursor::Arrow:
                default:
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);
                    break;
                }
            }

            void EndWindow() override
            {
                ImGui::End();
                if (window_border_open_) ImGui::PopStyleVar();
                if (window_padding_open_) ImGui::PopStyleVar();
                window_border_open_ = false;
                window_padding_open_ = false;
                window_id_ = 0;
            }

            static void PushUiId(const UiNodeId id)
            {
                const auto bits = static_cast<std::uint64_t>(id);
                ImGui::PushID(std::bit_cast<std::int32_t>(
                    static_cast<std::uint32_t>(bits >> 32U)));
                ImGui::PushID(std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(bits)));
            }

            static void PopUiId() { ImGui::PopID(); ImGui::PopID(); }

            bool BeginTabBar(const UiControl &control) override
            {
                PushUiId(control.id);
                if (ImGui::BeginTabBar(control.label.c_str())) return true;
                PopUiId();
                return false;
            }

            void EndTabBar() override
            {
                ImGui::EndTabBar();
                PopUiId();
            }

            bool BeginTabItem(const UiControl &control) override
            {
                PushUiId(control.id);
                const bool selected = ImGui::BeginTabItem(control.label.c_str());
                Observe(control, window_id_);
                if (observe_) observations_.back().selected = selected;
                if (selected) return true;
                PopUiId();
                return false;
            }

            void EndTabItem() override
            {
                ImGui::EndTabItem();
                PopUiId();
            }

            bool BeginMenuBar(const UiControl &control) override
            {
                PushUiId(control.id);
                if (ImGui::BeginMainMenuBar()) return true;
                PopUiId();
                return false;
            }

            void EndMenuBar() override
            {
                ImGui::EndMainMenuBar();
                PopUiId();
            }

            bool BeginMenu(const UiControl &control) override
            {
                PushUiId(control.id);
                const bool open = ImGui::BeginMenu(control.label.c_str(), control.enabled);
                Observe(control, window_id_);
                if (observe_) observations_.back().visible = true;
                if (open) return true;
                PopUiId();
                return false;
            }

            void EndMenu() override
            {
                ImGui::EndMenu();
                PopUiId();
            }

            void PushTheme(const UiTheme &theme) override
            {
                theme_stack_.push_back(theme);
                if (theme.font == UiFontRole::Code && code_font_ != nullptr)
                    ImGui::PushFont(code_font_);
                ImGui::PushStyleColor(ImGuiCol_Text, Color(theme.text));
                ImGui::PushStyleColor(ImGuiCol_TextDisabled, Color(theme.muted));
                ImGui::PushStyleColor(ImGuiCol_WindowBg, Color(theme.surface));
                ImGui::PushStyleColor(ImGuiCol_ChildBg, Color(theme.surface));
                ImGui::PushStyleColor(ImGuiCol_PopupBg, Color(theme.panel));
                ImGui::PushStyleColor(ImGuiCol_Border, Color(theme.border));
                ImGui::PushStyleColor(ImGuiCol_Separator, Color(theme.border));
                ImGui::PushStyleColor(ImGuiCol_TitleBg, Color(theme.surface));
                ImGui::PushStyleColor(ImGuiCol_TitleBgActive, Color(theme.panel));
                ImGui::PushStyleColor(ImGuiCol_TitleBgCollapsed, Color(theme.surface));
                ImGui::PushStyleColor(ImGuiCol_Header, Color(theme.raised));
                ImGui::PushStyleColor(ImGuiCol_HeaderHovered, Color(theme.border));
                ImGui::PushStyleColor(ImGuiCol_HeaderActive, Color(theme.selected));
                ImGui::PushStyleColor(ImGuiCol_Button, Color(theme.raised));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Color(theme.border));
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, Color(theme.selected));
                ImGui::PushStyleColor(ImGuiCol_FrameBg, Color(theme.panel));
                ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, Color(theme.raised));
                ImGui::PushStyleColor(ImGuiCol_FrameBgActive, Color(theme.border));
                ImGui::PushStyleColor(ImGuiCol_CheckMark, Color(theme.accent));
                ImGui::PushStyleColor(ImGuiCol_SliderGrab, Color(theme.accent));
                ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, Color(theme.accent_active));
                ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, Color(theme.raised));
                ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt, Color(theme.panel));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                    {theme.window_padding_x, theme.window_padding_y});
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                    {theme.frame_padding_x, theme.frame_padding_y});
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                    {theme.item_spacing_x, theme.item_spacing_y});
                ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing,
                    {theme.inner_spacing_x, theme.inner_spacing_y});
                ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, theme.window_rounding);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, theme.frame_rounding);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, theme.window_border_size);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, theme.frame_border_size);
            }

            void PopTheme() override
            {
                if (theme_stack_.empty())
                    throw std::logic_error("ImGui UI theme stack underflow");
                ImGui::PopStyleVar(8);
                ImGui::PopStyleColor(24);
                if (theme_stack_.back().font == UiFontRole::Code && code_font_ != nullptr)
                    ImGui::PopFont();
                theme_stack_.pop_back();
            }

            void SetHostContainer(const UiControl &container) override
            {
                window_id_ = container.id;
                if (!observe_) return;
                const ImVec2 position = ImGui::GetWindowPos();
                const ImVec2 size = ImGui::GetWindowSize();
                observations_.push_back({session_, frame_, container.id, 0, container.role,
                    container.label, container.description, container.value, container.enabled,
                    container.disabled_reason, ImGui::IsWindowFocused(),
                    ImGui::IsWindowHovered(), false,
                    {{position.x, position.y}, {position.x + size.x, position.y + size.y}},
                    UiGeometryProvenance::ActualBackend, false});
            }

            UiEditResult Control(const UiControl &control) override
            {
                return DrawControl(control, {});
            }

            UiEditResult IconControl(const UiControl &control, const UiIconMask icon) override
            {
                return DrawControl(control, icon);
            }

            UiEditResult DrawControl(const UiControl &control, const UiIconMask icon)
            {
                UiEditResult result{control.value, false, false, false};
                const auto id_bits = static_cast<std::uint64_t>(control.id);
                ImGui::PushID(std::bit_cast<std::int32_t>(
                    static_cast<std::uint32_t>(id_bits >> 32U)));
                ImGui::PushID(std::bit_cast<std::int32_t>(
                    static_cast<std::uint32_t>(id_bits)));
                const char *const widget_label = control.show_label
                    ? control.label.c_str() : "##value";
                if (!control.enabled) ImGui::BeginDisabled();
                const bool tinted = control.text_role != UiTextRole::Primary && !theme_stack_.empty();
                if (tinted) ImGui::PushStyleColor(ImGuiCol_Text, Color(TextColor(control.text_role)));
                switch (control.role)
                {
                case UiRole::Button:
                {
                    const bool emphasized = control.emphasized && !theme_stack_.empty();
                    if (emphasized)
                    {
                        const auto &theme = theme_stack_.back();
                        ImGui::PushStyleColor(ImGuiCol_Button, Color(theme.selected));
                        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Color(theme.selected_hovered));
                        ImGui::PushStyleColor(ImGuiCol_Border, Color(theme.accent_active));
                    }
                    const bool has_icon = icon.IsValid();
                    result.activated = ImGui::Button(has_icon ? "##icon" : control.label.c_str(),
                                                     {control.width, control.height});
                    if (has_icon)
                    {
                        const ImVec2 min = ImGui::GetItemRectMin();
                        const ImVec2 max = ImGui::GetItemRectMax();
                        const float size = std::min({18.0F, max.x - min.x, max.y - min.y});
                        DrawIcon(icon, {(min.x + max.x - size) * 0.5F,
                                        (min.y + max.y - size) * 0.5F}, size);
                        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                            ImGui::SetTooltip("%s", control.label.c_str());
                    }
                    if (emphasized) ImGui::PopStyleColor(3);
                    if (result.activated) result.action = UiActionKind::Activate;
                    break;
                }
                case UiRole::MenuItem:
                {
                    result.activated = ImGui::MenuItem(control.label.c_str(),
                        control.hint.empty() ? nullptr : control.hint.c_str(),
                        std::get<bool>(control.value), control.enabled);
                    if (result.activated) result.action = UiActionKind::Activate;
                    break;
                }
                case UiRole::CheckBox:
                {
                    bool value = std::get<bool>(control.value);
                    result.changed = ImGui::Checkbox(widget_label, &value);
                    result.value = value;
                    result.committed = result.changed;
                    if (result.changed) result.action = UiActionKind::Toggle;
                    break;
                }
                case UiRole::Selectable:
                {
                    const bool selected = std::get<bool>(control.value);
                    const bool themed = selected && !theme_stack_.empty();
                    if (themed)
                    {
                        ImGui::PushStyleColor(ImGuiCol_Header, Color(theme_stack_.back().selected));
                        ImGui::PushStyleColor(ImGuiCol_HeaderHovered,
                                              Color(theme_stack_.back().selected_hovered));
                    }
                    const ImGuiSelectableFlags flags = control.span_row
                        ? ImGuiSelectableFlags_SpanAllColumns : ImGuiSelectableFlags_None;
                    const bool has_icon = icon.IsValid();
                    const std::string label = has_icon ? "   " + control.label : control.label;
                    const ImVec2 cursor = ImGui::GetCursorScreenPos();
                    if (control.request_focus && control.enabled) ImGui::SetKeyboardFocusHere();
                    result.activated = ImGui::Selectable(label.c_str(), selected, flags,
                                                         {control.width, control.height});
                    if (has_icon && ImGui::IsItemVisible())
                    {
                        const float size = ImGui::GetFontSize();
                        DrawIcon(icon, cursor, size);
                    }
                    if (selected && control.selection_decoration && ImGui::IsItemVisible())
                    {
                        const auto &decoration = *control.selection_decoration;
                        const ImVec2 minimum = ImGui::GetItemRectMin();
                        const ImVec2 maximum = ImGui::GetItemRectMax();
                        ImDrawList *const draw = ImGui::GetWindowDrawList();
                        if (table_active_ && control.span_row)
                        {
                            const float row_padding = ImGui::GetStyle().CellPadding.y;
                            table_decorations_.push_back({
                                {table_origin_.x + 1.0F, minimum.y - row_padding + 1.0F},
                                {table_origin_.x + table_width_ - 1.0F,
                                 maximum.y + row_padding - 1.0F},
                                decoration.color, decoration.thickness,
                                decoration.emission_strength});
                        }
                        else
                        {
                            const ImU32 color = ImGui::ColorConvertFloat4ToU32(Color(decoration.color));
                            if (decoration.emission_strength > 0.0F)
                            {
                                const std::uint32_t region = next_glow_region_id_++;
                                BeginEditorGlowRegion(draw, region, minimum, maximum, 8.0F);
                                PushEditorGlowEmission(draw, region, color,
                                                       decoration.emission_strength);
                                draw->AddRect(minimum, maximum, color, 0.0F, 0,
                                              decoration.thickness);
                                PopEditorGlowEmission(draw, region);
                                EndEditorGlowRegion(draw, region);
                            }
                            else
                                draw->AddRect(minimum, maximum, color, 0.0F, 0,
                                              decoration.thickness);
                        }
                    }
                    if (themed) ImGui::PopStyleColor(2);
                    result.value = result.activated ? UiValue{true} : control.value;
                    result.changed = result.activated && !selected;
                    result.committed = result.activated;
                    if (result.activated) result.action = UiActionKind::Select;
                    break;
                }
                case UiRole::NumericInput:
                case UiRole::Slider:
                {
                    if (control.width > 0.0F) ImGui::SetNextItemWidth(control.width);
                    UiValue value = control.value;
                    result.changed = std::visit(
                        [&control, widget_label](auto &typed)
                        {
                            using ValueType = std::decay_t<decltype(typed)>;
                            if constexpr (std::is_arithmetic_v<ValueType> &&
                                          !std::is_same_v<ValueType, bool>)
                            {
                                const auto *minimum = control.minimum.has_value()
                                                          ? std::get_if<ValueType>(&*control.minimum)
                                                          : nullptr;
                                const auto *maximum = control.maximum.has_value()
                                                          ? std::get_if<ValueType>(&*control.maximum)
                                                          : nullptr;
                                if (control.role == UiRole::Slider)
                                    return ImGui::SliderScalar(widget_label,
                                        DataType(control.value), &typed, minimum, maximum);
                                return ImGui::DragScalar(widget_label, DataType(control.value),
                                    &typed, WidgetSpeed(control.step), minimum, maximum);
                            }
                            else
                                return false;
                        }, value);
                    result.value = std::move(value);
                    result.committed = ImGui::IsItemDeactivatedAfterEdit();
                    if (result.committed) result.action = UiActionKind::Commit;
                    else if (result.changed) result.action = UiActionKind::Edit;
                    break;
                }
                case UiRole::TextInput:
                {
                    if (control.width > 0.0F) ImGui::SetNextItemWidth(control.width);
                    const std::string &source = std::get<std::string>(control.value);
                    auto [buffer, inserted] = text_buffers_.try_emplace(control.id, source);
                    auto [revision, revision_inserted] = text_revisions_.try_emplace(
                        control.id, control.text_revision);
                    const bool was_active = text_active_[control.id];
                    if (!inserted && !was_active && buffer->second != source)
                        buffer->second = source;
                    if (!revision_inserted && revision->second != control.text_revision)
                        buffer->second = source;
                    revision->second = control.text_revision;
                    buffer->second.resize(4096, '\0');
                    if (control.request_focus) ImGui::SetKeyboardFocusHere();
                    ImGuiInputTextFlags flags = ImGuiInputTextFlags_None;
                    if (control.text_submit_on_enter)
                        flags |= ImGuiInputTextFlags_EnterReturnsTrue;
                    TextInputCallbackState callback_state{&control};
                    if (control.text_input_handler)
                    {
                        flags |= ImGuiInputTextFlags_CallbackEdit;
                        if (control.text_complete_on_tab)
                            flags |= ImGuiInputTextFlags_CallbackCompletion;
                        if (control.text_complete_on_shortcut && control.enabled && HasKeyboardFocus())
                        {
                            const auto id = ImGui::GetID(widget_label);
                            if (ImGui::GetActiveID() == id &&
                                ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Space, ImGuiInputFlags_None, id))
                            {
                                ImGui::SetKeyOwner(ImGuiKey_Space, id, ImGuiInputFlags_LockUntilRelease);
                                // Request the live text buffer and caret only on the completion frame.
                                callback_state.complete = true;
                                flags |= ImGuiInputTextFlags_CallbackAlways;
                            }
                        }
                        if (control.text_history_navigation)
                            flags |= ImGuiInputTextFlags_CallbackHistory;
                    }
                    const ImGuiInputTextCallback callback = control.text_input_handler
                        ? HandleTextInputCallback : nullptr;
                    bool submitted = false;
                    if (control.multiline)
                    {
                        submitted = ImGui::InputTextMultiline(widget_label,
                            buffer->second.data(), buffer->second.size(),
                            ImVec2(control.width, control.height), flags, callback,
                            &callback_state);
                    }
                    else
                    {
                        submitted = ImGui::InputTextWithHint(widget_label, control.hint.c_str(),
                            buffer->second.data(), buffer->second.size(), flags, callback,
                            &callback_state);
                    }
                    // This ImGui version shrinks TextA to the replacement length on BufDirty.
                    // Restore the fixed edit capacity so typing can continue after completion.
                    if (callback_state.replaced)
                        if (auto *edit = ImGui::GetInputTextState(ImGui::GetItemID()))
                            edit->TextA.resize(edit->BufCapacityA);
                    const std::size_t text_length = buffer->second.find('\0');
                    if (text_length != std::string::npos)
                        buffer->second.resize(text_length);
                    text_active_[control.id] = ImGui::IsItemActive();
                    result.changed = buffer->second != source;
                    result.cancelled = ImGui::IsItemFocused() &&
                                       ImGui::IsKeyPressed(ImGuiKey_Escape);
                    if (result.cancelled)
                    {
                        buffer->second = source;
                        result.value = source;
                        result.changed = false;
                        result.action = UiActionKind::Cancel;
                    }
                    else
                    {
                        result.value = buffer->second;
                        // Without EnterReturnsTrue, InputText returns true on every edit.
                        result.activated = control.text_submit_on_enter && submitted;
                        result.committed = ImGui::IsItemDeactivatedAfterEdit();
                        if (result.activated) result.action = UiActionKind::Activate;
                        else if (result.committed) result.action = UiActionKind::Commit;
                        else if (result.changed) result.action = UiActionKind::Edit;
                    }
                    break;
                }
                case UiRole::Combo:
                {
                    const auto selected = std::find_if(
                        control.choices.begin(), control.choices.end(),
                        [&control](const UiChoice &choice) { return choice.value == control.value; });
                    if (control.width > 0.0F) ImGui::SetNextItemWidth(control.width);
                    const char *preview = selected == control.choices.end()
                                              ? "Unavailable"
                                              : selected->label.c_str();
                    if (control.height > 0.0F)
                    {
                        const ImVec2 padding = ImGui::GetStyle().FramePadding;
                        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                            {padding.x, std::max(padding.y, (control.height - ImGui::GetFontSize()) * 0.5F)});
                    }
                    const bool open = ImGui::BeginCombo(widget_label, preview);
                    if (control.height > 0.0F) ImGui::PopStyleVar();
                    if (open)
                    {
                        for (const UiChoice &choice : control.choices)
                        {
                            const bool is_selected = choice.value == control.value;
                            if (ImGui::Selectable(choice.label.c_str(), is_selected))
                            {
                                result.value = choice.value;
                                result.changed = result.committed = true;
                                result.activated = true;
                                result.action = UiActionKind::Select;
                            }
                        }
                        ImGui::EndCombo();
                    }
                    break;
                }
                case UiRole::ColorPicker:
                {
                    if (control.width > 0.0F) ImGui::SetNextItemWidth(control.width);
                    UiColor color = std::get<UiColor>(control.value);
                    result.changed = ImGui::ColorEdit4(
                        widget_label, &color.r,
                        ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaPreviewHalf);
                    result.value = color;
                    result.committed = ImGui::IsItemDeactivatedAfterEdit();
                    if (result.committed) result.action = UiActionKind::Commit;
                    else if (result.changed) result.action = UiActionKind::Edit;
                    break;
                }
                default:
                    ImGui::TextDisabled("Unsupported neutral control: %s", control.label.c_str());
                    break;
                }
                result.hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
                result.active = ImGui::IsItemActive();
                if (tinted) ImGui::PopStyleColor();
                if (!control.enabled) ImGui::EndDisabled();
                if (!control.enabled && !control.disabled_reason.empty() && ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", control.disabled_reason.c_str());
                ImGui::PopID();
                ImGui::PopID();
                if (observe_)
                {
                    UiControl observed = control;
                    observed.value = result.value;
                    Observe(observed, window_id_, result.action);
                }
                return result;
            }

            UiCanvasResult Canvas(const UiControl &control, const UiVec2 requested_size,
                                  const std::span<const UiCanvasPrimitive> primitives) override
            {
                const std::vector<UiCanvasPrimitive> copy(primitives.begin(), primitives.end());
                return CanvasInteractive(control, requested_size,
                    [&copy](const UiCanvasResult &) { return copy; });
            }

            UiCanvasResult CanvasInteractive(
                const UiControl &control, const UiVec2 requested_size,
                const std::function<std::vector<UiCanvasPrimitive>(const UiCanvasResult &)> &build)
                override
            {
                const ImVec2 size{requested_size.x, requested_size.y};
                ImGui::PushID(std::bit_cast<std::int32_t>(
                    static_cast<std::uint32_t>(control.id >> 32U)));
                ImGui::PushID(std::bit_cast<std::int32_t>(
                    static_cast<std::uint32_t>(control.id)));
                if (!control.enabled) ImGui::BeginDisabled();
                ImGui::InvisibleButton("##canvas", size);
                if (!control.enabled) ImGui::EndDisabled();
                const ImVec2 minimum = ImGui::GetItemRectMin();
                const ImVec2 maximum = ImGui::GetItemRectMax();
                UiCanvasResult result{};
                result.hovered = ImGui::IsItemHovered();
                result.pressed = ImGui::IsItemClicked(ImGuiMouseButton_Left);
                const bool item_active = ImGui::IsItemActive();
                const bool item_focused = ImGui::IsItemFocused();
                const bool item_visible = ImGui::IsItemVisible();
                result.dragging = item_active && ImGui::IsMouseDown(ImGuiMouseButton_Left);
                const ImGuiIO &io = ImGui::GetIO();
                result.keyboard_focused = item_focused && !io.AppFocusLost;
                result.text_input_active = io.WantTextInput;
                result.released = active_canvas_id_ == control.id &&
                                  ImGui::IsMouseReleased(ImGuiMouseButton_Left);
                result.cancelled = active_canvas_id_ == control.id &&
                    (io.AppFocusLost || ImGui::IsKeyPressed(ImGuiKey_Escape) ||
                     (!io.MouseDown[ImGuiMouseButton_Left] && !result.released));
                if (result.pressed || result.dragging) active_canvas_id_ = control.id;
                if (result.released || result.cancelled) active_canvas_id_ = 0;
                result.secondary_dragging = result.hovered &&
                    ImGui::IsMouseDragging(ImGuiMouseButton_Right);
                result.secondary_pressed = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
                result.cancelled = result.cancelled || ImGui::GetIO().AppFocusLost;
                ImDrawList *const draw = ImGui::GetWindowDrawList();
                const float width = maximum.x - minimum.x;
                const float height = maximum.y - minimum.y;
                result.bounds = {{minimum.x, minimum.y}, {maximum.x, maximum.y}};
                result.geometry = UiGeometryProvenance::ActualBackend;
                Observe(control, window_id_);
                result.pointer_position = {ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y};
                if (result.hovered || result.dragging || result.secondary_dragging ||
                    active_canvas_id_ == control.id)
                {
                    const ImGuiIO &io = ImGui::GetIO();
                    result.pointer_delta = {io.MouseDelta.x, io.MouseDelta.y};
                    result.wheel_delta = io.MouseWheel;
                }
                if ((result.hovered || result.dragging) && width > 0.0F && height > 0.0F)
                {
                    const ImVec2 mouse = ImGui::GetIO().MousePos;
                    result.normalized_pointer = {
                        std::clamp((mouse.x - minimum.x) / width, 0.0F, 1.0F),
                        std::clamp((mouse.y - minimum.y) / height, 0.0F, 1.0F)};
                }
                std::vector<UiCanvasPrimitive> primitives;
                try
                {
                    primitives = build(result);
                }
                catch (...)
                {
                    ImGui::PopID();
                    ImGui::PopID();
                    throw;
                }
                draw->PushClipRect(minimum, maximum, true);
                const bool has_emission = std::any_of(primitives.begin(), primitives.end(),
                    [](const UiCanvasPrimitive &primitive)
                    { return primitive.emission_strength > 0.0F; });
                const std::uint32_t glow_region_id = has_emission ? next_glow_region_id_++ : 0U;
                if (has_emission)
                    BeginEditorGlowRegion(draw, glow_region_id, minimum, maximum, 8.0F);
                const auto point = [minimum, width, height](const UiVec2 value)
                {
                    return ImVec2{minimum.x + value.x * width, minimum.y + value.y * height};
                };
                for (const UiCanvasPrimitive &primitive : primitives)
                {
                    const ImU32 color = ImGui::ColorConvertFloat4ToU32(
                        {primitive.color.r, primitive.color.g,
                         primitive.color.b, primitive.color.a});
                    const ImVec2 first = point(primitive.first);
                    const ImVec2 second = point(primitive.second);
                    if (has_emission && primitive.emission_strength > 0.0F)
                        PushEditorGlowEmission(draw, glow_region_id, color,
                                               primitive.emission_strength);
                    switch (primitive.kind)
                    {
                    case UiCanvasPrimitiveKind::Line:
                        draw->AddLine(first, second, color, primitive.thickness);
                        break;
                    case UiCanvasPrimitiveKind::Triangle:
                        draw->AddTriangleFilled(first, second, point(primitive.third), color);
                        break;
                    case UiCanvasPrimitiveKind::FilledRect:
                        draw->AddRectFilled(first, second, color, primitive.radius,
                                            ImDrawFlags_RoundCornersAll);
                        break;
                    case UiCanvasPrimitiveKind::Rect:
                        draw->AddRect(first, second, color, primitive.radius,
                                      ImDrawFlags_RoundCornersAll, primitive.thickness);
                        break;
                    case UiCanvasPrimitiveKind::Circle:
                        draw->AddCircle(first, primitive.radius * std::min(width, height),
                                        color, 24, primitive.thickness);
                        break;
                    case UiCanvasPrimitiveKind::Text:
                    {
                        ImFont *const font = ImGui::GetFont();
                        const float size = ImGui::GetFontSize() * primitive.text_scale;
                        if (primitive.text_runs.empty())
                        {
                            const char *const begin = primitive.text.data();
                            const char *const end = begin + primitive.text.size();
                            const ImVec2 extent = font->CalcTextSizeA(size, 1.0e6F, 0.0F, begin, end);
                            draw->AddText(font, size,
                                {first.x - extent.x * primitive.text_anchor.x,
                                 first.y - extent.y * primitive.text_anchor.y}, color, begin, end);
                        }
                        else
                        {
                            std::vector<float> widths;
                            widths.reserve(primitive.text_runs.size());
                            float total_width = 0.0F;
                            for (const UiCanvasTextRun &run : primitive.text_runs)
                            {
                                const ImVec2 extent = font->CalcTextSizeA(size, 1.0e6F, 0.0F,
                                    run.text.data(), run.text.data() + run.text.size());
                                widths.push_back(extent.x);
                                total_width += extent.x;
                            }
                            float x = first.x - total_width * primitive.text_anchor.x;
                            const float y = first.y - size * primitive.text_anchor.y;
                            for (std::size_t index = 0; index < primitive.text_runs.size(); ++index)
                            {
                                const UiCanvasTextRun &run = primitive.text_runs[index];
                                const ImU32 run_color = ImGui::ColorConvertFloat4ToU32(
                                    {run.color.r, run.color.g, run.color.b, run.color.a});
                                draw->AddText(font, size, {x, y}, run_color,
                                    run.text.data(), run.text.data() + run.text.size());
                                x += widths[index];
                            }
                        }
                        break;
                    }
                    case UiCanvasPrimitiveKind::Image:
                    {
                        const UiRect image_bounds{{first.x, first.y}, {second.x, second.y}};
                        if (draw_image_) draw_image_(primitive.image, image_bounds, draw);
                        break;
                    }
                    }
                    if (has_emission && primitive.emission_strength > 0.0F)
                        PopEditorGlowEmission(draw, glow_region_id);
                }
                if (has_emission) EndEditorGlowRegion(draw, glow_region_id);
                draw->PopClipRect();
                ImGui::PopID();
                ImGui::PopID();
                return result;
            }

            void Text(const std::string_view text) override
            {
                ImGui::TextUnformatted(text.data(), text.data() + text.size());
            }

            void SameLine() override { ImGui::SameLine(); }

            void RightAlignNextItem(const float width) override
            {
                ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - width);
            }

            UiVec2 AvailableContent() const noexcept override
            {
                const ImVec2 available = ImGui::GetContentRegionAvail();
                return {available.x, available.y};
            }

            void Section(const std::string_view text) override
            {
                const std::string label{text};
                ImGui::PushStyleColor(ImGuiCol_Text, Color(TextColor(UiTextRole::Accent)));
                ImGui::PushStyleVar(ImGuiStyleVar_SeparatorTextPadding, {0.0F, 1.0F});
                ImGui::SeparatorText(label.c_str());
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();
            }

            void WrappedText(const std::string_view text) override
            {
                ImGui::PushTextWrapPos(0.0F);
                Text(text);
                ImGui::PopTextWrapPos();
            }

            void ObserveItem(const UiControl &item) override
            {
                Observe(item, window_id_);
            }

            bool BeginTable(const UiNodeId id, const std::span<const UiTableColumn> columns,
                            const float height, const bool headers) override
            {
                table_origin_ = ImGui::GetCursorScreenPos();
                table_width_ = ImGui::GetContentRegionAvail().x;
                table_decorations_.clear();
                std::array<std::string, 32> labels;
                for (std::size_t index = 0; index < columns.size(); ++index)
                    labels[index] = columns[index].label;
                PushUiId(id);
                ImGuiTableFlags flags = ImGuiTableFlags_SizingStretchProp;
                if (height > 0.0F)
                    flags |= ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
                             ImGuiTableFlags_BordersInnerH;
                if (!ImGui::BeginTable("##table", static_cast<int>(columns.size()), flags,
                                       {0.0F, height}))
                {
                    PopUiId();
                    return false;
                }
                table_active_ = true;
                for (std::size_t index = 0; index < columns.size(); ++index)
                {
                    const float width = columns[index].width;
                    ImGui::TableSetupColumn(labels[index].c_str(),
                        width > 0.0F ? ImGuiTableColumnFlags_WidthFixed
                                     : ImGuiTableColumnFlags_WidthStretch, width);
                }
                if (headers)
                {
                    if (height > 0.0F) ImGui::TableSetupScrollFreeze(0, 1);
                    ImGui::TableHeadersRow();
                }
                return true;
            }

            void EndTable() override
            {
                ImGui::EndTable();
                table_active_ = false;
                ImDrawList *const draw = ImGui::GetWindowDrawList();
                const ImVec2 window_clip_min = draw->GetClipRectMin();
                const ImVec2 window_clip_max = draw->GetClipRectMax();
                for (const PendingTableDecoration &decoration : table_decorations_)
                {
                    draw->PushClipRect(
                        {std::max(table_origin_.x, window_clip_min.x), window_clip_min.y},
                        {std::min(table_origin_.x + table_width_, window_clip_max.x),
                         window_clip_max.y}, false);
                    const ImU32 color = ImGui::ColorConvertFloat4ToU32(Color(decoration.color));
                    if (decoration.emission_strength > 0.0F)
                    {
                        const std::uint32_t region = next_glow_region_id_++;
                        BeginEditorGlowRegion(draw, region, decoration.minimum,
                                              decoration.maximum, 8.0F);
                        PushEditorGlowEmission(draw, region, color, decoration.emission_strength);
                        draw->AddRect(decoration.minimum, decoration.maximum, color, 0.0F, 0,
                                      decoration.thickness);
                        PopEditorGlowEmission(draw, region);
                        EndEditorGlowRegion(draw, region);
                    }
                    else
                        draw->AddRect(decoration.minimum, decoration.maximum, color, 0.0F, 0,
                                      decoration.thickness);
                    draw->PopClipRect();
                }
                table_decorations_.clear();
                PopUiId();
            }

            void TableRow(const bool highlighted) override
            {
                ImGui::TableNextRow();
                if (highlighted && !theme_stack_.empty())
                    ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1,
                        ImGui::ColorConvertFloat4ToU32(Color(theme_stack_.back().selected)));
            }

            void TableColumn() override { ImGui::TableNextColumn(); }

            UiListRange BeginVirtualList(const UiNodeId id, const std::size_t item_count,
                                         const float row_height,
                                         const bool scroll_to_end) override
            {
                if (virtual_list_open_)
                    throw std::logic_error("ImGui UI backend virtual lists cannot be nested");
                PushUiId(id);
                virtual_list_open_ = true;
                virtual_list_child_open_ = !table_active_;
                const bool visible = !virtual_list_child_open_ || ImGui::BeginChild(
                    "##virtual-list", {0.0F, 0.0F}, false,
                    ImGuiWindowFlags_HorizontalScrollbar);
                if (!visible || item_count == 0)
                    return {};
                if (scroll_to_end)
                    ImGui::SetScrollY(ImGui::GetScrollMaxY());
                const std::size_t bounded_count = std::min(
                    item_count, static_cast<std::size_t>(std::numeric_limits<int>::max()));
                list_clipper_.Begin(static_cast<int>(bounded_count), row_height);
                list_clipper_started_ = true;
                if (!list_clipper_.Step())
                    return {};
                return {static_cast<std::size_t>(list_clipper_.DisplayStart),
                        static_cast<std::size_t>(list_clipper_.DisplayEnd)};
            }

            void EndVirtualList() override
            {
                if (!virtual_list_open_)
                    throw std::logic_error("ImGui UI backend has no virtual list to end");
                if (list_clipper_started_)
                {
                    list_clipper_.End();
                    list_clipper_started_ = false;
                }
                if (virtual_list_child_open_)
                    ImGui::EndChild();
                virtual_list_child_open_ = false;
                PopUiId();
                virtual_list_open_ = false;
            }

            void SetClipboardText(const std::string_view text) override
            {
                const std::string null_terminated{text};
                ImGui::SetClipboardText(null_terminated.c_str());
            }

            UiColor TextColor(const UiTextRole role) const noexcept
            {
                if (theme_stack_.empty())
                {
                    const ImVec4 color = ImGui::GetStyleColorVec4(ImGuiCol_Text);
                    return {color.x, color.y, color.z, color.w};
                }
                const UiTheme &theme = theme_stack_.back();
                switch (role)
                {
                case UiTextRole::Muted: return theme.muted;
                case UiTextRole::Accent: return theme.accent;
                case UiTextRole::Warning: return theme.accent_active;
                case UiTextRole::Error: return theme.error;
                case UiTextRole::Success: return theme.success;
                case UiTextRole::Primary: return theme.text;
                }
                return theme.text;
            }

            void StyledText(const std::string_view text, const UiTextRole role) override
            {
                ImGui::PushStyleColor(ImGuiCol_Text, Color(TextColor(role)));
                Text(text);
                ImGui::PopStyleColor();
            }

            static void DrawIcon(const UiIconMask icon, const ImVec2 origin, const float size)
            {
                const float dx = size / static_cast<float>(icon.width);
                const float dy = size / static_cast<float>(icon.height);
                const ImU32 tint = ImGui::GetColorU32(ImGuiCol_Text);
                ImDrawList *const draw = ImGui::GetWindowDrawList();
                for (std::uint32_t y = 0; y < icon.height; ++y)
                {
                    for (std::uint32_t x = 0; x < icon.width; ++x)
                    {
                        const auto alpha = icon.alpha[static_cast<std::size_t>(y) * icon.width + x];
                        if (alpha == 0) continue;
                        const ImU32 opacity = ((tint >> IM_COL32_A_SHIFT) * alpha) / 255U;
                        const ImVec2 point{origin.x + x * dx, origin.y + y * dy};
                        draw->AddRectFilled(point, {point.x + dx, point.y + dy},
                            (tint & ~IM_COL32_A_MASK) | (opacity << IM_COL32_A_SHIFT));
                    }
                }
            }

            UiFrameResult EndFrame(const std::uint64_t frame) override
            {
                if (title_drag_.id && !window_bounds_.contains(title_drag_.id)) title_drag_ = {};
                return {frame, true, ImGui::GetIO().WantTextInput,
                        ImGui::GetIO().WantCaptureMouse,
                        observe_ ? observations_ : std::vector<UiNodeObservation>{}};
            }

            void AbortFrame() noexcept override
            {
                title_drag_ = {};
                while (!theme_stack_.empty())
                    PopTheme();
                observations_.clear();
            }

            void Shutdown() noexcept override
            {
                title_drag_ = {};
                text_buffers_.clear();
                text_active_.clear();
                text_revisions_.clear();
                text_active_.clear();
                while (!theme_stack_.empty())
                    PopTheme();
            }

            void Observe(const UiControl &control, const UiNodeId parent,
                         const std::optional<UiActionKind> action = std::nullopt)
            {
                if (!observe_) return;
                const ImVec2 min = ImGui::GetItemRectMin();
                const ImVec2 max = ImGui::GetItemRectMax();
                const UiRect bounds{{min.x, min.y}, {max.x, max.y}};
                const ImDrawList *const draw_list = ImGui::GetWindowDrawList();
                const ImVec2 clip_min = draw_list->GetClipRectMin();
                const ImVec2 clip_max = draw_list->GetClipRectMax();
                const UiRect clip{{clip_min.x, clip_min.y}, {clip_max.x, clip_max.y}};
                const std::optional<UiRect> clipped_bounds = Intersect(
                    Intersect(clip, ViewportBounds()), bounds);

                UiNodeObservation observation{};
                observation.session = session_;
                observation.frame = frame_;
                observation.id = control.id;
                observation.parent = parent;
                observation.role = control.role;
                observation.label = control.label;
                observation.description = control.description;
                observation.hint = control.hint;
                if (HasIntrinsicValue(control.role)) observation.value = control.value;
                observation.enabled = control.enabled;
                observation.disabled_reason = control.disabled_reason;
                observation.focused = ImGui::IsItemFocused();
                observation.hovered = ImGui::IsItemHovered();
                observation.clipped = !Contains(bounds, clipped_bounds);
                observation.bounds = bounds;
                observation.geometry = UiGeometryProvenance::ActualBackend;
                observation.active = ImGui::IsItemActive();
                observation.actions = control.actions;
                observation.last_action = action;
                observation.unit = control.unit;
                observation.domain_summary = control.domain_summary;
                observation.minimum = control.minimum;
                observation.maximum = control.maximum;
                observation.step = control.step;
                observation.choices = control.choices;
                observation.style_id = control.style_id;
                if (control.role == UiRole::Selectable || control.role == UiRole::MenuItem)
                    observation.selected = std::get<bool>(control.value);
                observation.visible = ImGui::IsItemVisible() && clipped_bounds.has_value();
                observation.clipped_bounds = clipped_bounds;
                observations_.push_back(std::move(observation));
            }

            static std::optional<UiRect> Intersect(const UiRect a, const UiRect b) noexcept
            {
                const UiRect result{{std::max(a.min.x, b.min.x), std::max(a.min.y, b.min.y)},
                                    {std::min(a.max.x, b.max.x), std::min(a.max.y, b.max.y)}};
                if (result.min.x >= result.max.x || result.min.y >= result.max.y)
                    return std::nullopt;
                return result;
            }

            static std::optional<UiRect> Intersect(const std::optional<UiRect> a,
                                                    const UiRect b) noexcept
            {
                return a ? Intersect(*a, b) : std::nullopt;
            }

            UiRect ViewportBounds() const noexcept
            {
                return {viewport_.logical_origin,
                    {viewport_.logical_origin.x + viewport_.logical_extent.x,
                     viewport_.logical_origin.y + viewport_.logical_extent.y}};
            }

            static bool Contains(const UiRect outer, const std::optional<UiRect> inner) noexcept
            {
                return inner && inner->min.x <= outer.min.x && inner->min.y <= outer.min.y &&
                    inner->max.x >= outer.max.x && inner->max.y >= outer.max.y;
            }

            static bool HasIntrinsicValue(const UiRole role) noexcept
            {
                return role == UiRole::CheckBox || role == UiRole::Selectable ||
                    role == UiRole::MenuItem ||
                    role == UiRole::TextInput || role == UiRole::NumericInput ||
                    role == UiRole::Slider || role == UiRole::Combo;
            }

            struct PendingTableDecoration
            {
                ImVec2 minimum{};
                ImVec2 maximum{};
                UiColor color{};
                float thickness = 1.0F;
                float emission_strength = 0.0F;
            };

            ImFont *code_font_ = nullptr; // Borrowed from the host font atlas.
            UiSessionId session_ = 0;
            std::uint64_t frame_ = 0;
            UiNodeId window_id_ = 0;
            bool window_lock_toggled_ = false;
            UiWindowMove window_move_ = UiWindowMove::None;
            struct TitleDrag
            {
                UiNodeId id = 0;
                bool dragging = false;
            } title_drag_;
            UiNodeId active_canvas_id_ = 0;
            std::uint32_t next_glow_region_id_ = 1;
            bool observe_ = false;
            bool window_padding_open_ = false;
            bool window_border_open_ = false;
            bool virtual_list_open_ = false;
            bool virtual_list_child_open_ = false;
            bool table_active_ = false;
            bool list_clipper_started_ = false;
            ImVec2 table_origin_{};
            float table_width_ = 0.0F;
            ImGuiListClipper list_clipper_;
            std::vector<UiTheme> theme_stack_;
            std::vector<PendingTableDecoration> table_decorations_;
            UiViewportInfo viewport_{};
            std::unordered_map<UiNodeId, UiViewportInfo> window_viewports_;
            std::unordered_map<UiNodeId, UiRect> window_bounds_;
            std::unordered_map<UiNodeId, std::string> text_buffers_;
            std::unordered_map<UiNodeId, std::uint64_t> text_revisions_;
            std::unordered_map<UiNodeId, bool> text_active_;
            std::vector<UiNodeObservation> observations_;
            UiImageDrawCallback draw_image_;
        };
    }

    std::unique_ptr<IUiBackend> CreateImGuiInlineBackend()
    {
        return CreateImGuiInlineBackend(nullptr);
    }

    std::unique_ptr<IUiBackend> CreateImGuiInlineBackend(
        ImFont *code_font, UiImageDrawCallback draw_image)
    {
        return std::make_unique<ImGuiInlineBackend>(code_font, std::move(draw_image));
    }
}
