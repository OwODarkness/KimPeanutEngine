#ifndef KPENGINE_EDITOR_MENUBAR_COMPONENT_H
#define KPENGINE_EDITOR_MENUBAR_COMPONENT_H

#include "editor/ui/component/editor_ui_component.h"

#include <functional>
#include <string>
#include <vector>

namespace kpengine::editor
{
    struct MenuItem
    {
        std::string title;
        std::string short_cut;
        bool enabled = true;
        std::function<void()> on_click;
        std::function<bool()> is_selected;
        std::string id;
    };

    struct Menu
    {
        std::string title;
        std::vector<MenuItem> items;
        bool enabled = true;
        std::string id;
    };

    class EditorMainMenuBarComponent final : public EditorUIComponent
    {
    public:
        explicit EditorMainMenuBarComponent(const std::vector<Menu> &menus);
        void Render() override;
        void RenderWithContext(ui::UiContext &context) override;

    private:
        std::vector<Menu> menus_;
    };
}

#endif
