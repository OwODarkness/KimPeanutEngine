#ifndef KPENGINE_ASSET_EDITOR_BROWSER_VIEW_H
#define KPENGINE_ASSET_EDITOR_BROWSER_VIEW_H

#include <functional>
#include <string_view>
#include <utility>

#include "asset_browser_model.h"

namespace kpengine::editor::ui { class UiContext; }

namespace kpengine::editor
{
    class AssetBrowserView final
    {
    public:
        explicit AssetBrowserView(AssetBrowserModel &model) noexcept : model_(model) {}
        using OpenReferences = std::function<void(std::string_view stable_key)>;
        void SetOpenReferences(OpenReferences callback) { open_references_ = std::move(callback); }
        void Update(bool visible);
        void Draw(ui::UiContext &context);

    private:
        void DrawToolbar(ui::UiContext &context);
        void DrawFolders(ui::UiContext &context);
        void DrawRows(ui::UiContext &context);
        void DrawDetails(ui::UiContext &context);
        AssetBrowserModel &model_;
        OpenReferences open_references_;
        bool initial_refresh_attempted_ = false;
    };
}

#endif
