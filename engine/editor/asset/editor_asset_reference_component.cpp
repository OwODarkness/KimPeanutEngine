#include "editor/asset/editor_asset_reference_component.h"

namespace kpengine::editor
{
    EditorAssetReferenceComponent::EditorAssetReferenceComponent(
        AssetReferenceViewModel &model)
        : view_(model)
    {}

    void EditorAssetReferenceComponent::SetLocateInBrowser(LocateInBrowser callback)
    {
        view_.SetLocateInBrowser(std::move(callback));
    }

    void EditorAssetReferenceComponent::DrawContent(ui::UiContext &context)
    {
        view_.Draw(context);
    }
}
