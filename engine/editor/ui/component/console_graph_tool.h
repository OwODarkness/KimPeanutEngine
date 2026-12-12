#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace kpengine::render
{
    struct RenderGraphObservationFrame;
}

namespace kpengine::editor
{
    namespace ui { class UiContext; }

    class ConsoleGraphTool final
    {
    public:
        void Draw(ui::UiContext &context, std::shared_ptr<const render::RenderGraphObservationFrame> frame);

    private:
        void DrawRanking(ui::UiContext &context, const render::RenderGraphObservationFrame &frame);
        void DrawPass(ui::UiContext &context, const render::RenderGraphObservationFrame &frame);

        std::shared_ptr<const render::RenderGraphObservationFrame> held_;
        std::vector<std::size_t> ranking_;
        std::string selected_pass_;
        std::size_t detail_offset_ = 0;
        bool cpu_first_ = false;
        bool show_links_ = false;
    };
}
