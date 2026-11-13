#include <gtest/gtest.h>

#include "settings/editor_presentation_settings.h"

namespace kpengine::settings
{
    TEST(EditorPresentationSettingsTest, RegistersSharedBackgroundAndLogPalette)
    {
        SettingsRegistry registry;
        ASSERT_TRUE(RegisterEditorPresentationSettings(registry));
        ASSERT_TRUE(registry.Seal());

        const auto section = registry.FindSection(kEditorAppearanceSection);
        ASSERT_TRUE(section.has_value());
        EXPECT_EQ(section->properties.size(), 24u);
        EXPECT_EQ(section->allowed_save_scopes,
                  (std::vector<SettingSaveScope>{SettingSaveScope::User}));
        EXPECT_EQ(section->apply_policy, SettingApplyPolicy::Live);
    }

    TEST(EditorPresentationSettingsTest, AppliesAndPublishesLivePaletteChanges)
    {
        SettingsRegistry registry;
        ASSERT_TRUE(RegisterEditorPresentationSettings(registry));
        ASSERT_TRUE(registry.Seal());

        EditorPresentationSettingsProvider provider;
        provider.Initialize(registry.GetResolvedSnapshot());
        auto binding = registry.BindProvider(kEditorAppearanceSection, provider);
        ASSERT_TRUE(binding);

        const SettingsEditResult pending = registry.SubmitEdit(
            kEditorAppearanceSection, registry.GetValuesRevision(),
            {{"background_red", reflection::ReflectionValue{0.25}}},
            SettingsEditOrigin::Editor);
        EXPECT_EQ(pending.status, SettingsEditStatus::Pending);
        EXPECT_EQ(registry.PumpProviders(), 1u);

        const auto result = registry.GetEditResult(pending.request_id);
        ASSERT_TRUE(result.has_value());
        EXPECT_EQ(result->status, SettingsEditStatus::Applied);
        EXPECT_FLOAT_EQ(provider.Snapshot().background_color[0], 0.25f);
        EXPECT_GT(provider.Snapshot().revision, 0u);
    }
}
