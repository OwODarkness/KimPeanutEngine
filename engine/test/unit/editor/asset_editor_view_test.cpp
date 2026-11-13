#include <gtest/gtest.h>

#include <memory>
#include <string>

#include "editor_ui/ui_recording_backend.h"
#include "editor_ui/ui_session.h"
#include "runtime/asset/editor/asset_browser_view.h"
#include "runtime/asset/editor/asset_reference_view.h"

namespace
{
    using namespace kpengine;

    class CatalogSource final : public asset::IAssetCatalogSnapshotSource
    {
    public:
        asset::AssetCatalogSnapshot snapshot;
        asset::AssetCatalogSnapshot CaptureAssetCatalog() override { return snapshot; }
    };

    asset::AssetCatalogNode MakeNode(std::uint32_t id, std::string key, std::string name,
                                     std::string type)
    {
        asset::AssetCatalogNode node;
        node.id.value = id;
        node.stable_key = std::move(key);
        node.display_name = std::move(name);
        node.type_name = std::move(type);
        node.availability = asset::AssetCatalogAvailability::LoadedArchiveProduct;
        node.dependency_coverage = asset::AssetCatalogDependencyCoverage::Complete;
        return node;
    }

    void SetAssetHost(editor::ui::UiContext &context)
    {
        editor::ui::UiControl host;
        host.id = 1;
        host.role = editor::ui::UiRole::Panel;
        host.label = "Asset Browser";
        context.SetHostContainer(host);
    }
}

TEST(AssetEditorViewTest, BrowserUsesNeutralControlsAndStableAssetRows)
{
    using namespace kpengine;
    CatalogSource source;
    source.snapshot.revision = 7;
    source.snapshot.nodes.push_back(MakeNode(0, "asset:mesh:crate", "Crate", "Mesh"));

    editor::AssetBrowserModel model;
    model.SetSource(&source);
    ASSERT_TRUE(model.Refresh());
    model.Select("asset:mesh:crate");
    editor::AssetBrowserView view(model);

    auto backend = std::make_unique<editor::ui::UiRecordingBackend>();
    auto *const recorded = backend.get();
    editor::ui::UiSession session(std::move(backend));
    ASSERT_TRUE(session.Initialize({}));
    ASSERT_TRUE(session.BeginFrame({.observe = true}));
    SetAssetHost(session.Context());
    view.Draw(session.Context());
    const editor::ui::UiFrameResult frame = session.EndFrame();

    ASSERT_TRUE(frame.complete);
    const auto found = std::find_if(recorded->Operations().begin(), recorded->Operations().end(),
        [](const editor::ui::UiOperation &operation)
        {
            return operation.kind == editor::ui::UiOperation::Kind::Control &&
                   operation.control.label == "Crate";
        });
    ASSERT_NE(found, recorded->Operations().end());
    EXPECT_EQ(found->control.role, editor::ui::UiRole::Selectable);
    EXPECT_EQ(found->control.value, editor::ui::UiValue{true});
    EXPECT_NE(found->control.description.find("asset:mesh:crate"), std::string::npos);
    session.Shutdown();
}

TEST(AssetEditorViewTest, ReferenceViewUsesNeutralActions)
{
    using namespace kpengine;
    CatalogSource source;
    source.snapshot.revision = 3;
    source.snapshot.nodes.push_back(MakeNode(0, "asset:level", "Level", "Level"));

    editor::AssetBrowserModel browser;
    browser.SetSource(&source);
    ASSERT_TRUE(browser.Refresh());
    editor::AssetReferenceViewModel model(browser);
    model.SetRoot("asset:level");
    editor::AssetReferenceView view(model);

    auto backend = std::make_unique<editor::ui::UiRecordingBackend>();
    auto *const recorded = backend.get();
    editor::ui::UiSession session(std::move(backend));
    ASSERT_TRUE(session.Initialize({}));
    ASSERT_TRUE(session.BeginFrame({.observe = true}));
    SetAssetHost(session.Context());
    view.Draw(session.Context());
    const editor::ui::UiFrameResult frame = session.EndFrame();

    ASSERT_TRUE(frame.complete);
    const auto found = std::find_if(recorded->Operations().begin(), recorded->Operations().end(),
        [](const editor::ui::UiOperation &operation)
        {
            return operation.kind == editor::ui::UiOperation::Kind::Control &&
                   operation.control.label == "Expand all";
        });
    ASSERT_NE(found, recorded->Operations().end());
    EXPECT_EQ(found->control.role, editor::ui::UiRole::Button);
    session.Shutdown();
}
