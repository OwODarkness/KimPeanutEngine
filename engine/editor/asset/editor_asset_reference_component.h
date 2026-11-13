#ifndef KPENGINE_EDITOR_ASSET_REFERENCE_COMPONENT_H
#define KPENGINE_EDITOR_ASSET_REFERENCE_COMPONENT_H

#include <string_view>

#include "runtime/asset/editor/asset_reference_view.h"
#include "editor/ui/component/editor_panel_content.h"
#include <functional>

namespace kpengine::editor
{
    class EditorAssetReferenceComponent final : public EditorPanelContent
    {
    public:
        explicit EditorAssetReferenceComponent(AssetReferenceViewModel &model);

        using LocateInBrowser = std::function<void(std::string_view stable_key)>;
        void SetLocateInBrowser(LocateInBrowser locate_in_browser);

        void DrawContent(ui::UiContext &context) override;

    private:
        void Update(bool visible) override { view_.Update(visible); }
        AssetReferenceView view_;
    };
}

#endif // KPENGINE_EDITOR_ASSET_REFERENCE_COMPONENT_H
