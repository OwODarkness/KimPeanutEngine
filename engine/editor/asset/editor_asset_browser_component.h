#ifndef KPENGINE_EDITOR_ASSET_BROWSER_COMPONENT_H
#define KPENGINE_EDITOR_ASSET_BROWSER_COMPONENT_H

#include <string_view>

#include "runtime/asset/editor/asset_browser_view.h"
#include "editor/ui/component/editor_panel_content.h"
#include <functional>

namespace kpengine::editor
{
    // The Asset Browser panel. It is a dock-hosted panel like any other, so it owns no
    // window geometry: the dock host places it, and movability comes from being dragged
    // between docks.
    //
    // SceneEditor supplies the host window; AssetEditor owns the neutral view.
    class EditorAssetBrowserComponent final : public EditorPanelContent
    {
    public:
        explicit EditorAssetBrowserComponent(AssetBrowserModel &model);

        // Bound by AB1.3. Until it is, no "Open References" control is rendered at all,
        // rather than one that silently does nothing.
        using OpenReferences = std::function<void(std::string_view stable_key)>;
        void SetOpenReferences(OpenReferences open_references);

        void DrawContent(ui::UiContext &context) override;

    private:
        void Update(bool visible) override { view_.Update(visible); }
        AssetBrowserView view_;
    };
}

#endif // KPENGINE_EDITOR_ASSET_BROWSER_COMPONENT_H
