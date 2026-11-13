#include "editor/ui/component/editor_menubar_component.h"

#include "editor_ui/ui_backend.h"

namespace kpengine::editor
{
    EditorMainMenuBarComponent::EditorMainMenuBarComponent(const std::vector<Menu> &menus)
        : menus_(menus)
    {
    }

    void EditorMainMenuBarComponent::Render()
    {
    }

    void EditorMainMenuBarComponent::RenderWithContext(ui::UiContext &context)
    {
        auto menu_bar = context.MenuBar({.id = "editor.main_menu", .label = "Main Menu"});
        if (!menu_bar.Visible()) return;

        for (const Menu &menu : menus_)
        {
            const std::string menu_key = menu.id.empty() ? menu.title : menu.id;
            auto menu_scope = context.Menu({.id = "editor.menu." + menu_key,
                .label = menu.title, .enabled = menu.enabled});
            if (!menu_scope.Visible()) continue;

            for (const MenuItem &item : menu.items)
            {
                const std::string item_key = item.id.empty() ? item.title : item.id;
                const std::string id = "editor.menu_item." + menu_key + "." + item_key;
                const auto result = context.MenuItem({.id = id, .label = item.title,
                    .enabled = item.enabled, .hint = item.short_cut},
                    item.is_selected && item.is_selected());
                if (result.activated && item.on_click) item.on_click();
            }
        }
    }
}
