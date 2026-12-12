#ifndef KPENGINE_EDITOR_CONSOLE_COMPONENT_H
#define KPENGINE_EDITOR_CONSOLE_COMPONENT_H

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "editor/ui/component/console_graph_tool.h"
#include "editor/ui/component/console_shader_lab.h"
#include "editor/ui/component/editor_panel_content.h"
#include "editor_ui/ui_types.h"
#include "runtime/command/editor/command_console_model.h"

namespace kpengine::editor
{
    struct ConsoleSources
    {
        std::function<render::ShaderLabProgress()> lab;
        std::function<std::shared_ptr<const render::RenderGraphObservationFrame>()> graph;
    };

    class EditorConsoleComponent final : public EditorPanelContent
    {
    public:
        explicit EditorConsoleComponent(runtime::command::CommandRegistry *registry,
                                        ConsoleSources sources = {});
        ~EditorConsoleComponent() override;

        void RequestInputFocus() noexcept
        {
            model_.ClearCompletions();
            opening_ = true;
        }

        void DrawContent(ui::UiContext &context) override;

    private:
        void Update(bool visible) override;
        void DrawCli(ui::UiContext &context);
        enum class Tool { Cli, ShaderLab, Graph };

        runtime::command::CommandConsoleModel model_;
        ConsoleSources sources_;
        ConsoleShaderLab lab_;
        ConsoleGraphTool graph_;
        Tool tool_ = Tool::Cli;
        bool opening_ = true;
        bool first_open_ = true;
        bool focus_input_ = false;
        std::string input_text_;
        std::uint64_t input_revision_ = 0;
    };
}

#endif
