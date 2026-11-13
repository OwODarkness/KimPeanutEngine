#include "editor/asset/editor_asset_browser_component.h"

namespace kpengine::editor
{
    EditorAssetBrowserComponent::EditorAssetBrowserComponent(AssetBrowserModel &model)
        : view_(model)
    {}

    void EditorAssetBrowserComponent::SetOpenReferences(OpenReferences callback)
    {
        view_.SetOpenReferences(std::move(callback));
    }

    void EditorAssetBrowserComponent::DrawContent(ui::UiContext &context)
    {
        view_.Draw(context);
    }
}
