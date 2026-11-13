#ifndef KPENGINE_EDITOR_UI_COMPONENT_H
#define KPENGINE_EDITOR_UI_COMPONENT_H

namespace kpengine::editor
{
    namespace ui { class UiContext; }
    class EditorUIComponent
    {
    public:
        virtual ~EditorUIComponent() = default;
        virtual void Update(bool visible) { (void)visible; }
        virtual void Render() = 0;
        virtual void RenderWithContext(ui::UiContext &context)
            {
                (void)context;
                Render();
            }
    };

}

#endif
