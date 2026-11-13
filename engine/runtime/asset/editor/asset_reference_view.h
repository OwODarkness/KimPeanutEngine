#ifndef KPENGINE_ASSET_EDITOR_REFERENCE_VIEW_H
#define KPENGINE_ASSET_EDITOR_REFERENCE_VIEW_H

#include <functional>
#include <string_view>
#include <utility>

#include "asset_reference_view_model.h"

namespace kpengine::editor::ui { class UiContext; }

namespace kpengine::editor
{
    class AssetReferenceView final
    {
    public:
        explicit AssetReferenceView(AssetReferenceViewModel &model) noexcept : model_(model) {}
        using LocateInBrowser = std::function<void(std::string_view stable_key)>;
        void SetLocateInBrowser(LocateInBrowser callback) { locate_in_browser_ = std::move(callback); }
        void Update(bool visible);
        void Draw(ui::UiContext &context);

    private:
        void DrawDetails(ui::UiContext &context);
        AssetReferenceViewModel &model_;
        LocateInBrowser locate_in_browser_;
        bool copied_ = false;
    };
}

#endif
