#include "editor_presentation_settings.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

namespace kpengine::settings
{
    namespace
    {
        constexpr std::array<const char *, 4> kChannels{"red", "green", "blue", "alpha"};
        constexpr std::array<const char *, 5> kLevels{
            "debug", "info", "warning", "error", "fatal"};

        SettingPropertyDefinition ColorChannel(
            std::string key, std::string label, const float value,
            const std::string &group)
        {
            reflection::ReflectionPropertyMetadata metadata{};
            metadata.display_name = std::move(label);
            metadata.category = group;
            metadata.semantic = reflection::ReflectionWidgetSemantic::Color;
            metadata.minimum = 0.0;
            metadata.maximum = 1.0;
            metadata.step = 0.01;
            return {std::move(key), reflection::ReflectionValueType::FloatingPoint,
                    reflection::ReflectionValue{static_cast<double>(value)},
                    std::move(metadata)};
        }

        std::string PropertyKey(const std::string &group, const char *channel)
        {
            return group + "_" + channel;
        }

        std::optional<double> ReadChannel(const SettingValues &values,
                                          const std::string &key)
        {
            const auto found = values.find(key);
            if (found == values.end())
                return std::nullopt;
            if (const double *value = found->second.TryGet<double>())
                return *value;
            return std::nullopt;
        }

        bool ReadSnapshot(const SettingValues &values,
                          EditorPresentationSettingsSnapshot &snapshot)
        {
            for (std::size_t channel = 0; channel < kChannels.size(); ++channel)
            {
                const auto value = ReadChannel(values,
                    PropertyKey("background", kChannels[channel]));
                if (!value) return false;
                snapshot.background_color[channel] = static_cast<float>(*value);
            }
            for (std::size_t level = 0; level < kLevels.size(); ++level)
            {
                for (std::size_t channel = 0; channel < kChannels.size(); ++channel)
                {
                    const auto value = ReadChannel(values,
                    PropertyKey(std::string{"log_"} + kLevels[level],
                                    kChannels[channel]));
                    if (!value) return false;
                    snapshot.log_colors[level][channel] = static_cast<float>(*value);
                }
            }
            return true;
        }

        SettingSectionDefinition MakeSection()
        {
            EditorPresentationSettingsSnapshot defaults;
            SettingSectionDefinition section{};
            section.key = kEditorAppearanceSection;
            section.label = "Editor appearance";
            section.category = "Editor";
            section.properties.reserve(24);
            for (std::size_t channel = 0; channel < kChannels.size(); ++channel)
            {
                section.properties.push_back(ColorChannel(
                    PropertyKey("background", kChannels[channel]),
                    std::string{"Background "} + kChannels[channel],
                    defaults.background_color[channel], "Background"));
            }
            for (std::size_t level = 0; level < kLevels.size(); ++level)
            {
                for (std::size_t channel = 0; channel < kChannels.size(); ++channel)
                {
                    const std::string group = std::string{"Log / "} + kLevels[level];
                    section.properties.push_back(ColorChannel(
                        PropertyKey(std::string{"log_"} + kLevels[level],
                                    kChannels[channel]),
                        std::string{kLevels[level]} + " " + kChannels[channel],
                        defaults.log_colors[level][channel], group));
                }
            }
            section.allowed_save_scopes = {SettingSaveScope::User};
            section.apply_policy = SettingApplyPolicy::Live;
            section.validate = [](const SettingValues &values)
            {
                EditorPresentationSettingsSnapshot candidate;
                if (!ReadSnapshot(values, candidate))
                    return SettingValidationResult::Reject(
                        "editor appearance requires all color channels");
                return SettingValidationResult{};
            };
            return section;
        }
    }

    SettingsResult RegisterEditorPresentationSettings(SettingsRegistry &registry)
    {
        return registry.RegisterSection(MakeSection());
    }

    void EditorPresentationSettingsProvider::Initialize(
        const SettingsResolvedSnapshot &resolved)
    {
        for (const ResolvedSettingsSection &section : resolved.sections)
        {
            if (section.key != kEditorAppearanceSection)
                continue;
            SettingValues values;
            for (const auto &[key, property] : section.properties)
                values.emplace(key, property.value);
            EditorPresentationSettingsSnapshot candidate;
            if (ReadSnapshot(values, candidate))
            {
                candidate.revision = section.revision;
                std::lock_guard lock(mutex_);
                snapshot_ = candidate;
            }
            return;
        }
    }

    EditorPresentationSettingsSnapshot
    EditorPresentationSettingsProvider::Snapshot() const
    {
        std::lock_guard lock(mutex_);
        return snapshot_;
    }

    void EditorPresentationSettingsProvider::Apply(
        const SettingsApplyRequest &request, SettingsCompletionHandle completion)
    {
        EditorPresentationSettingsSnapshot candidate;
        if (request.section_key != kEditorAppearanceSection ||
            !ReadSnapshot(request.candidate_values, candidate))
        {
            completion.Complete({SettingsProviderOutcome::Rejected, {},
                                 "invalid editor appearance values"});
            return;
        }
        {
            std::lock_guard lock(mutex_);
            candidate.revision = snapshot_.revision + 1;
            snapshot_ = candidate;
        }
        completion.Complete({SettingsProviderOutcome::Applied,
                             request.candidate_values, {}});
    }
}
