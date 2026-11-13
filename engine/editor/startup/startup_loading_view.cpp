#include "editor/startup/startup_loading_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "editor/ui/editor_icons.h"
#include "editor/startup/startup_icosahedron.h"
#include "editor_ui/ui_backend.h"

namespace kpengine::editor::startup
{
    namespace
    {
        constexpr ui::UiColor Rgba(const std::uint8_t red, const std::uint8_t green,
                                   const std::uint8_t blue, const std::uint8_t alpha = 255U)
        {
            constexpr float inverse = 1.0F / 255.0F;
            return {red * inverse, green * inverse, blue * inverse, alpha * inverse};
        }

        constexpr ui::UiColor kBackground = Rgba(7, 11, 18);
        constexpr ui::UiColor kPanel = Rgba(12, 20, 31, 245);
        constexpr ui::UiColor kAccent = Rgba(64, 219, 232);
        constexpr ui::UiColor kAccentDim = Rgba(32, 118, 139);
        constexpr ui::UiColor kText = Rgba(224, 237, 242);
        constexpr ui::UiColor kMuted = Rgba(122, 151, 166);
        constexpr ui::UiColor kGold = Rgba(255, 190, 73);
        constexpr ui::UiColor kFailure = Rgba(255, 101, 116);
        constexpr ui::UiColor kSuccess = Rgba(120, 238, 185);

        ui::UiVec2 Normalize(const float x, const float y,
                             const ui::UiVec2 extent) noexcept
        {
            const float width = std::max(1.0F, extent.x);
            const float height = std::max(1.0F, extent.y);
            return {x / width, y / height};
        }

        void AddLine(std::vector<ui::UiCanvasPrimitive> &out, const ui::UiVec2 extent,
                     const float x1, const float y1, const float x2, const float y2,
                     const ui::UiColor color, const float thickness = 1.0F,
                     const float emission = 0.0F)
        {
            out.push_back({.kind = ui::UiCanvasPrimitiveKind::Line,
                .first = Normalize(x1, y1, extent), .second = Normalize(x2, y2, extent),
                .color = color, .thickness = thickness, .emission_strength = emission});
        }

        void AddRect(std::vector<ui::UiCanvasPrimitive> &out, const ui::UiVec2 extent,
                     const float x1, const float y1, const float x2, const float y2,
                     const ui::UiColor color, const bool filled,
                     const float thickness = 1.0F, const float radius = 0.0F,
                     const float emission = 0.0F)
        {
            out.push_back({.kind = filled ? ui::UiCanvasPrimitiveKind::FilledRect
                                          : ui::UiCanvasPrimitiveKind::Rect,
                .first = Normalize(x1, y1, extent), .second = Normalize(x2, y2, extent),
                .color = color, .thickness = thickness, .radius = radius,
                .emission_strength = emission});
        }

        void AddText(std::vector<ui::UiCanvasPrimitive> &out, const ui::UiVec2 extent,
                     const float x, const float y, std::string text,
                     const ui::UiColor color, const float scale = 1.0F,
                     const float emission = 0.0F, const ui::UiVec2 anchor = {})
        {
            out.push_back({.kind = ui::UiCanvasPrimitiveKind::Text,
                .first = Normalize(x, y, extent), .color = color,
                .text = std::move(text), .text_anchor = anchor, .text_scale = scale,
                .emission_strength = emission});
        }

        void AddCircle(std::vector<ui::UiCanvasPrimitive> &out, const ui::UiVec2 extent,
                       const float x, const float y, const float radius,
                       const ui::UiColor color, const float thickness = 1.0F,
                       const float emission = 0.0F)
        {
            out.push_back({.kind = ui::UiCanvasPrimitiveKind::Circle,
                .first = Normalize(x, y, extent), .color = color,
                .thickness = thickness, .radius = radius / std::max(1.0F, std::min(extent.x, extent.y)),
                .emission_strength = emission});
        }

        void DrawCornerMarks(std::vector<ui::UiCanvasPrimitive> &out,
                             const ui::UiVec2 extent,
                             const float left, const float top,
                             const float right, const float bottom)
        {
            constexpr float length = 20.0F;
            const ui::UiColor color = Rgba(64, 219, 232, 190);
            AddLine(out, extent, left, top, left + length, top, color, 2.0F);
            AddLine(out, extent, left, top, left, top + length, color, 2.0F);
            AddLine(out, extent, right - length, top, right, top, color, 2.0F);
            AddLine(out, extent, right, top, right, top + length, color, 2.0F);
            AddLine(out, extent, left, bottom - length, left, bottom, color, 2.0F);
            AddLine(out, extent, left, bottom, left + length, bottom, color, 2.0F);
            AddLine(out, extent, right - length, bottom, right, bottom, color, 2.0F);
            AddLine(out, extent, right, bottom - length, right, bottom, color, 2.0F);
        }

        std::array<std::uint8_t, 7> DigitalGlyphRows(const char character) noexcept
        {
            switch (character)
            {
            case 'A': return {0b01110, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001};
            case 'E': return {0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b11111};
            case 'G': return {0b01111, 0b10000, 0b10000, 0b10111, 0b10001, 0b10001, 0b01111};
            case 'I': return {0b11111, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b11111};
            case 'K': return {0b10001, 0b10010, 0b10100, 0b11000, 0b10100, 0b10010, 0b10001};
            case 'M': return {0b10001, 0b11011, 0b10101, 0b10101, 0b10001, 0b10001, 0b10001};
            case 'N': return {0b10001, 0b11001, 0b10101, 0b10011, 0b10001, 0b10001, 0b10001};
            case 'P': return {0b11110, 0b10001, 0b10001, 0b11110, 0b10000, 0b10000, 0b10000};
            case 'T': return {0b11111, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100};
            case 'U': return {0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110};
            default: return {};
            }
        }

        const char *StatusLabel(const EditorLoadingViewModel &model,
                                const bool compact) noexcept
        {
            if (model.failed) return "FAULT";
            if (model.closing) return compact ? "STOP" : "SHUTDOWN";
            if (model.ready) return "ONLINE";
            return compact ? "BOOT" : "BOOT SEQUENCE";
        }

        ui::UiColor StatusColor(const EditorLoadingViewModel &model) noexcept
        {
            if (model.failed) return kFailure;
            if (model.closing) return kMuted;
            if (model.ready) return kSuccess;
            return kAccent;
        }

        void DrawIcosahedron(std::vector<ui::UiCanvasPrimitive> &out,
                             const ui::UiVec2 extent,
                             const float rail_left, const float rail_top,
                             const float rail_right, const float rail_bottom,
                             const double elapsed_seconds,
                             const EditorLoadingViewModel &model,
                             const bool glow_enabled)
        {
            constexpr float minimum_width = 132.0F;
            constexpr float minimum_height = 168.0F;
            if (rail_right - rail_left < minimum_width || rail_bottom - rail_top < minimum_height)
                return;

            ui::UiColor rear = Rgba(32, 118, 139, 66);
            ui::UiColor front = kAccent;
            if (model.failed)
            {
                rear = Rgba(150, 52, 67, 68);
                front = Rgba(255, 101, 116, 235);
            }
            else if (model.closing)
            {
                rear = Rgba(87, 111, 124, 48);
                front = Rgba(122, 151, 166, 160);
            }
            else if (model.ready)
            {
                rear = Rgba(57, 126, 103, 60);
                front = Rgba(120, 238, 185, 210);
            }

            const float visual_size = std::min(rail_right - rail_left, rail_bottom - rail_top);
            const float radius = std::min(154.0F, visual_size * 0.27F);
            const LoadingIcosahedronPoint center{
                rail_left + (rail_right - rail_left) * 0.5F,
                rail_top + (rail_bottom - rail_top) * 0.5F};
            const LoadingIcosahedronFrame frame =
                ProjectLoadingIcosahedron(elapsed_seconds, center, radius);
            for (const LoadingIcosahedronProjectedEdge &edge : frame.edges)
            {
                const auto &a = frame.vertices[edge.a];
                const auto &b = frame.vertices[edge.b];
                AddLine(out, extent, a.x, a.y, b.x, b.y, rear, 1.0F);
            }
            for (const LoadingIcosahedronProjectedEdge &edge : frame.edges)
            {
                if (edge.front_facing_weight <= 0.001F) continue;
                const auto &a = frame.vertices[edge.a];
                const auto &b = frame.vertices[edge.b];
                const auto alpha = static_cast<std::uint8_t>(
                    std::clamp(edge.front_facing_weight, 0.0F, 1.0F) * front.a * 255.0F);
                const ui::UiColor color{front.r, front.g, front.b, alpha / 255.0F};
                const float thickness = 1.0F + 0.8F * edge.front_facing_weight;
                const float emission = glow_enabled && !model.failed && !model.closing
                    ? 1.0F : 0.0F;
                AddLine(out, extent, a.x, a.y, b.x, b.y, color, thickness, emission);
            }

            if (glow_enabled && !model.failed && !model.closing &&
                std::isfinite(elapsed_seconds) && elapsed_seconds >= 0.0)
            {
                constexpr std::array<std::string_view, 2> messages{
                    "0101 1100 0010", "1010 0011 0110"};
                for (std::size_t index = 0; index < messages.size(); ++index)
                {
                    const double phase = std::fmod(elapsed_seconds + index * 2.45, 5.8);
                    if (phase >= 2.1) continue;
                    const float progress = static_cast<float>(phase / 2.1);
                    const float fade_in = std::clamp(progress / 0.34F, 0.0F, 1.0F);
                    const float fade_out = std::clamp((1.0F - progress) / 0.50F, 0.0F, 1.0F);
                    const float fade = std::min(fade_in * fade_in * (3.0F - 2.0F * fade_in),
                                                fade_out * fade_out * (3.0F - 2.0F * fade_out));
                    const float orbit = static_cast<float>(elapsed_seconds * 0.22 + index * 2.7);
                    const float x = center.x + std::sin(orbit) * radius * 1.08F;
                    const float y = center.y + std::cos(orbit * 0.83F) * radius * 0.78F - progress * 9.0F;
                    const ui::UiColor color{0.37F, 0.70F, 0.76F, fade * 0.62F};
                    AddText(out, extent, x, y, std::string{messages[index]}, color, 0.62F);
                }
            }
        }
    }

    StartupLoadingView::StartupLoadingView()
        : started_at_(std::chrono::steady_clock::now())
    {
        LoadLogo();
    }

    StartupLoadingView::~StartupLoadingView() = default;

    void StartupLoadingView::LoadLogo()
    {
        EditorIconCatalog catalog;
        if (!catalog.Load()) return;
        const image_io::ImageDecodeResult decoded = catalog.LoadImage(EditorIcon::Application);
        if (!decoded.result.success || !decoded.image.IsValid() ||
            decoded.image.format != image_io::ImagePixelFormat::Rgba8 ||
            decoded.image.width == 0U || decoded.image.height == 0U)
            return;

        const image_io::ImageBuffer &image = decoded.image;
        for (std::uint32_t y = 0; y < 56U; ++y)
        {
            const std::uint32_t source_y_top = ((2U * y + 1U) * image.height) / 112U;
            const std::uint32_t source_y = image.height - 1U - source_y_top;
            for (std::uint32_t x = 0; x < 56U; ++x)
            {
                const std::uint32_t source_x = ((2U * x + 1U) * image.width) / 112U;
                const std::size_t offset =
                    (static_cast<std::size_t>(source_y) * image.width + source_x) * 4U;
                const std::uint8_t red = image.pixels[offset];
                const std::uint8_t green = image.pixels[offset + 1U];
                const std::uint8_t blue = image.pixels[offset + 2U];
                const std::uint8_t alpha = image.pixels[offset + 3U];
                if (alpha >= 16U && (red >= 22U || green >= 22U || blue >= 22U))
                    logo_pixels_[static_cast<std::size_t>(y) * 56U + x] =
                        Rgba(red, green, blue, alpha);
            }
        }
        has_logo_ = std::any_of(logo_pixels_.begin(), logo_pixels_.end(),
                                [](const ui::UiColor &pixel) { return pixel.a > 0.0F; });
    }

    void StartupLoadingView::Draw(ui::UiContext &context,
                                  const EditorLoadingViewModel &model,
                                  const bool glow_enabled)
    {
        const ui::UiViewportInfo &viewport = context.Viewport();
        const ui::UiVec2 extent = viewport.logical_extent;
        if (extent.x <= 0.0F || extent.y <= 0.0F) return;

        const auto now = std::chrono::steady_clock::now();
        const double elapsed = std::chrono::duration<double>(now - started_at_).count();
        const float width = extent.x;
        const float height = extent.y;
        const float card_width = std::min(780.0F, std::max(320.0F, width - 48.0F));
        const float card_height = std::min(478.0F, std::max(390.0F, height - 48.0F));
        const float card_left = (width - card_width) * 0.5F;
        const float card_top = (height - card_height) * 0.5F;
        const float card_right = card_left + card_width;
        const float card_bottom = card_top + card_height;
        const float pad = std::min(34.0F, card_width * 0.07F);
        const float content_left = card_left + pad;
        const float content_right = card_right - pad;
        const float content_width = content_right - content_left;
        const bool compact = content_width < 420.0F;

        std::vector<ui::UiCanvasPrimitive> primitives;
        primitives.reserve(1900U);
        AddRect(primitives, extent, 0.0F, 0.0F, width, height, kBackground, true);
        const float grid_offset = std::fmod(static_cast<float>(elapsed) * 4.0F, 44.0F);
        for (float x = grid_offset; x < width; x += 44.0F)
            AddLine(primitives, extent, x, 0.0F, x, height, Rgba(70, 135, 160, 17));
        for (float y = 0.0F; y < height; y += 44.0F)
            AddLine(primitives, extent, 0.0F, y, width, y, Rgba(70, 135, 160, 17));

        const float rail_left = 28.0F;
        const float rail_top = std::max(24.0F, card_top + 8.0F);
        const float rail_right = card_left - 28.0F;
        const float rail_bottom = std::min(card_bottom - 8.0F, height - 54.0F);
        DrawIcosahedron(primitives, extent, rail_left, rail_top, rail_right, rail_bottom,
                        elapsed, model, glow_enabled);

        AddRect(primitives, extent, card_left, card_top, card_right, card_bottom,
                kPanel, true, 1.0F, 12.0F);
        AddRect(primitives, extent, card_left, card_top, card_right, card_bottom,
                Rgba(53, 113, 137, 155), false, 1.0F, 12.0F);
        DrawCornerMarks(primitives, extent, card_left, card_top, card_right, card_bottom);

        const float top = card_top + 27.0F;
        AddText(primitives, extent, content_left, top,
                compact ? "KPE  /  RUNTIME" : "KIMPEANUT ENGINE  /  RUNTIME", kAccent);
        const char *const status = StatusLabel(model, compact);
        const ui::UiColor status_color = StatusColor(model);
        const float status_x = content_right - static_cast<float>(std::char_traits<char>::length(status)) * 8.0F;
        AddRect(primitives, extent, status_x - 13.0F, top + 3.0F,
                status_x - 7.0F, top + 9.0F, status_color, true);
        const float status_emission = glow_enabled && !model.failed && !model.closing ? 1.0F : 0.0F;
        AddText(primitives, extent, status_x, top, status, status_color, 1.0F,
                status_emission);
        AddLine(primitives, extent, content_left, top + 22.0F,
                content_right, top + 22.0F, Rgba(64, 111, 133, 100));

        const float brand_width = std::min(content_width, 510.0F);
        constexpr float icon_extent = 88.0F;
        const float brand_top = top + 39.0F;
        const float icon_left = content_left;
        const float icon_top = brand_top + 7.0F;
        if (has_logo_)
        {
            constexpr float source_step = icon_extent / 56.0F;
            for (std::uint32_t y = 0; y < 56U; ++y)
            {
                for (std::uint32_t x = 0; x < 56U; ++x)
                {
                    const ui::UiColor color = logo_pixels_[static_cast<std::size_t>(y) * 56U + x];
                    if (color.a <= 0.0F) continue;
                    AddRect(primitives, extent,
                        icon_left + x * source_step, icon_top + y * source_step,
                        icon_left + (x + 1U) * source_step + 0.25F,
                        icon_top + (y + 1U) * source_step + 0.25F, color, true);
                }
            }
        }
        else
        {
            AddCircle(primitives, extent, icon_left + icon_extent * 0.5F,
                      icon_top + icon_extent * 0.5F, icon_extent * 0.42F,
                      kGold, 2.0F);
        }

        const float display_left = content_left + 103.0F;
        const float display_top = brand_top + 5.0F;
        const float display_right = content_left + brand_width;
        const float display_bottom = brand_top + 99.0F;
        AddRect(primitives, extent, display_left, display_top, display_right, display_bottom,
                Rgba(8, 15, 22), true, 1.0F, 5.0F);
        AddRect(primitives, extent, display_left, display_top, display_right, display_bottom,
                Rgba(157, 108, 45, 185), false, 1.0F, 5.0F);
        AddLine(primitives, extent, display_left + 1.0F, display_top + 1.0F,
                display_right - 1.0F, display_top + 1.0F, Rgba(255, 190, 73, 115));

        constexpr std::array<std::string_view, 2> brand_lines{"KIMPEANUT", "ENGINE"};
        const float display_width = display_right - display_left;
        const float pitch = std::min(5.0F, (display_width - 20.0F) / 61.0F);
        const float text_height = pitch * 15.0F;
        const float text_top = display_top + ((display_bottom - display_top) - text_height) * 0.5F;
        for (std::size_t line_index = 0; line_index < brand_lines.size(); ++line_index)
        {
            const std::string_view line = brand_lines[line_index];
            const float line_width = (line.size() * 5.0F + (line.size() - 1U) * 1.5F) * pitch;
            const float line_left = display_left + (display_width - line_width) * 0.5F;
            const float line_top = text_top + static_cast<float>(line_index) * pitch * 8.0F;
            for (std::size_t character = 0; character < line.size(); ++character)
            {
                const auto rows = DigitalGlyphRows(line[character]);
                const float character_left = line_left + static_cast<float>(character) * pitch * 6.5F;
                for (std::size_t row = 0; row < rows.size(); ++row)
                {
                    for (std::uint32_t column = 0; column < 5U; ++column)
                    {
                        const bool lit = (rows[row] & (1U << (4U - column))) != 0U;
                        const float dot_left = character_left + column * pitch;
                        const float dot_top = line_top + row * pitch;
                        const float size = pitch * (lit ? 0.68F : 0.34F);
                        if (lit && glow_enabled)
                            AddRect(primitives, extent, dot_left - pitch * 0.18F,
                                dot_top - pitch * 0.18F, dot_left + size + pitch * 0.18F,
                                dot_top + size + pitch * 0.18F, Rgba(255, 174, 50, 45), true,
                                1.0F, 0.0F, 0.35F);
                        AddRect(primitives, extent, dot_left, dot_top, dot_left + size,
                            dot_top + size, lit ? kGold : Rgba(108, 78, 38, 100), true);
                    }
                }
            }
        }

        const float details_top = brand_top + 114.0F;
        AddText(primitives, extent, content_left, details_top,
                "INITIALIZING WORKSPACE", kMuted);
        AddText(primitives, extent, content_left, details_top + 23.0F,
                model.stage_label, kText, 1.0F);
        const float line_y = details_top + 52.0F;
        AddLine(primitives, extent, content_left, line_y, content_right, line_y,
                Rgba(64, 111, 133, 75));
        const float progress_y = line_y + 20.0F;
        AddText(primitives, extent, content_left, progress_y,
                model.closing ? "SHUTDOWN PROGRESS" : "STARTUP PROGRESS", kMuted);
        char progress_text[16]{};
        if (model.determinate)
            std::snprintf(progress_text, sizeof(progress_text), "%02.0f%%", model.fraction * 100.0F);
        else
            std::snprintf(progress_text, sizeof(progress_text), "SYNC%.*s",
                static_cast<int>(static_cast<int>(elapsed * 2.0) % 4), "...");
        AddText(primitives, extent, content_right, progress_y, progress_text, kAccent,
                1.0F, status_emission, {1.0F, 0.0F});

        const float bar_y = progress_y + 20.0F;
        constexpr int segment_count = 48;
        constexpr float gap = 3.0F;
        const float segment_width = (content_width - gap * (segment_count - 1)) / segment_count;
        const float fill_fraction = model.determinate
            ? model.fraction : std::fmod(static_cast<float>(elapsed) * 0.18F, 0.72F);
        const int filled_count = static_cast<int>(fill_fraction * segment_count);
        const float pulse_x = content_left +
            std::fmod(static_cast<float>(elapsed) * 135.0F, std::max(1.0F, content_width));
        for (int index = 0; index < segment_count; ++index)
        {
            const float x = content_left + index * (segment_width + gap);
            ui::UiColor color = Rgba(22, 42, 54);
            float emission = 0.0F;
            if (index < filled_count)
            {
                color = kAccent;
                emission = glow_enabled ? 0.6F : 0.0F;
            }
            else if (!model.determinate && std::abs(x - pulse_x) < 28.0F)
            {
                color = kAccentDim;
            }
            AddRect(primitives, extent, x, bar_y, x + segment_width, bar_y + 8.0F,
                    color, true, 1.0F, 2.0F, emission);
        }

        const float telemetry_y = bar_y + 23.0F;
        AddText(primitives, extent, content_left, telemetry_y, model.counts_label, kMuted);
        AddText(primitives, extent, content_left, telemetry_y + 20.0F,
                model.current_item.empty() ? "SYSTEM CHECKS RUNNING" : model.current_item,
                kMuted);
        if (model.failed && !model.diagnostic.empty())
        {
            const float diagnostic_y = card_bottom - 47.0F;
            AddRect(primitives, extent, content_left, diagnostic_y - 7.0F,
                    content_right, card_bottom - 20.0F, Rgba(91, 27, 38, 170), true, 1.0F, 4.0F);
            AddText(primitives, extent, content_left + 9.0F, diagnostic_y,
                    model.diagnostic, Rgba(255, 165, 174));
        }

        AddText(primitives, extent, 28.0F, height - 31.0F,
                "KPE  //  GRAPHICS INITIALIZATION", kMuted);
        AddText(primitives, extent, width - 28.0F, height - 31.0F,
                "REALTIME STARTUP MONITOR", kMuted, 1.0F, 0.0F, {1.0F, 0.0F});

        const ui::UiVec2 origin = viewport.logical_origin;
        auto window = context.Window({
            .id = "startup.loading.window", .label = "Startup Loading",
            .window_no_title_bar = true, .window_no_background = true,
            .window_no_border = true, .window_no_collapse = true,
            .window_no_saved_settings = true, .window_no_bring_to_front = true,
            .window_no_inputs = true, .window_padding_zero = true,
        }, origin, extent);
        if (window.ContentVisible())
        {
            context.Canvas({.id = "startup.loading.canvas", .label = "Startup Loading",
                .width = extent.x, .height = extent.y, .fixed_geometry = true,
                .semantic_role = ui::UiRole::Canvas}, extent, std::move(primitives));
        }
    }
}
