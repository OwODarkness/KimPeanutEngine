#include "actor_inspector_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "actor_property_widget.h"
#include "editor_ui/ui_backend.h"

namespace kpengine::gameplay::editor
{
    namespace ui = ::kpengine::editor::ui;
    using ::kpengine::editor::ActorEditorModel;
    using ::kpengine::editor::ActorEditorPropertyKey;
    using ::kpengine::editor::ActorPropertyWidgetKind;
    using ::kpengine::editor::ActorPropertyWidgetPolicy;
    using ::kpengine::editor::FormatReflectionValue;
    using ::kpengine::editor::ResolveActorPropertyWidget;

    std::string MakeActorInspectorPropertyControlId(
        const gameplay::ActorHandle actor,
        const gameplay::ComponentInstanceId component,
        const reflection::ReflectionPropertyId property)
    {
        return "gameplay.inspector." + std::to_string(actor.id) + "." +
            std::to_string(actor.generation) + "." +
            std::to_string(component.value) + "." + std::to_string(property.value);
    }

    namespace
    {
        std::string ShortTypeName(const std::string_view name)
        {
            const std::size_t separator = name.find_last_of('.');
            return std::string{separator == std::string_view::npos
                                   ? name : name.substr(separator + 1)};
        }

        std::string PropertyLabel(
            const reflection::ReflectionPropertyDescriptor &descriptor)
        {
            return descriptor.metadata.display_name.empty()
                ? descriptor.name : descriptor.metadata.display_name;
        }

        bool EnumOptionMatches(const reflection::ReflectionValue &value,
                               const std::int64_t option)
        {
            if (const std::int64_t *const current = value.TryGet<std::int64_t>())
                return *current == option;
            if (const std::uint64_t *const current = value.TryGet<std::uint64_t>())
                return option >= 0 && *current == static_cast<std::uint64_t>(option);
            return false;
        }

        ui::UiControlDescriptor PropertyControl(const std::string &id,
                const reflection::ReflectionPropertyDescriptor &descriptor,
                const bool enabled, const std::string_view reason = {})
        {
            ui::UiControlDescriptor control{};
            control.id = id;
            control.label = PropertyLabel(descriptor);
            control.description = descriptor.metadata.tooltip;
            control.enabled = enabled;
            control.disabled_reason = reason;
            control.show_label = false;
            return control;
        }

        void Submit(ActorEditorModel &model,
                    const gameplay::ActorEditorSnapshot &actor,
                    const gameplay::ComponentEditorSnapshot &component,
                    const reflection::ReflectionPropertyDescriptor &descriptor,
                    reflection::ReflectionValue value)
        {
            (void)model.SubmitPropertyEdit(actor.actor, component.component,
                component.type, descriptor.id, std::move(value));
        }

        std::string Diagnostic(const ActorPropertyWidgetPolicy &policy,
                               const gameplay::PropertyValueSnapshot &snapshot,
                               const bool pending)
        {
            if (pending)
                return "A property edit is pending";
            return policy.diagnostic.empty() ? snapshot.diagnostic : policy.diagnostic;
        }

        struct Vector3PropertySpec
        {
            std::string_view label;
            std::array<std::string_view, 3> channels;
        };

        constexpr std::array kTransformVectors{
            Vector3PropertySpec{"Location", {"transform.location.x", "transform.location.y",
                                                "transform.location.z"}},
            Vector3PropertySpec{"Rotation", {"transform.rotation.pitch", "transform.rotation.yaw",
                                                "transform.rotation.roll"}},
            Vector3PropertySpec{"Scale", {"transform.scale.x", "transform.scale.y",
                                             "transform.scale.z"}},
        };

        struct Vector3Channel
        {
            const reflection::ReflectionPropertyDescriptor *descriptor = nullptr;
            const gameplay::PropertyValueSnapshot *snapshot = nullptr;
        };

        Vector3Channel FindVector3Channel(
            const gameplay::ComponentEditorSnapshot &component,
            const reflection::IReflectionCatalog &catalog,
            const std::string_view name)
        {
            for (const gameplay::PropertyValueSnapshot &property : component.properties)
            {
                const reflection::ReflectionPropertyDescriptor *const descriptor =
                    catalog.FindProperty(component.type, property.property);
                if (descriptor != nullptr && descriptor->name == name)
                    return {descriptor, &property};
            }
            return {};
        }

        bool ContainsProperty(const std::vector<reflection::ReflectionPropertyId> &properties,
                              const reflection::ReflectionPropertyId property)
        {
            return std::find(properties.begin(), properties.end(), property) != properties.end();
        }

        bool DrawVector3Properties(
            ui::UiContext &context, ActorEditorModel &model,
            const gameplay::ActorEditorSnapshot &actor,
            const gameplay::ComponentEditorSnapshot &component,
            const reflection::IReflectionCatalog &catalog,
            std::unordered_map<ActorEditorPropertyKey, reflection::ReflectionValue,
                               ::kpengine::editor::ActorEditorPropertyKeyHash> &numeric_drafts,
            std::vector<reflection::ReflectionPropertyId> &grouped_properties)
        {
            constexpr std::array<ui::UiTableColumn, 4> columns{{
                {"Vector", 82.0F}, {"X / Pitch", 0.0F}, {"Y / Yaw", 0.0F}, {"Z / Roll", 0.0F}}};
            const std::string actor_handle = std::to_string(actor.actor.id) + ":" +
                std::to_string(actor.actor.generation);
            const std::string table_id = "gameplay.inspector.vectors." + actor_handle + "." +
                std::to_string(component.component.value);
            bool numeric_control_active = false;

            context.Table(table_id, columns, 0.0F, true, [&]
            {
                for (const Vector3PropertySpec &spec : kTransformVectors)
                {
                    std::array<Vector3Channel, 3> channels{};
                    bool complete = true;
                    for (std::size_t index = 0; index < channels.size(); ++index)
                    {
                        channels[index] = FindVector3Channel(component, catalog, spec.channels[index]);
                        complete = complete && channels[index].descriptor != nullptr &&
                            channels[index].snapshot != nullptr;
                    }
                    if (!complete)
                        continue;

                    context.TableRow(table_id + "." + std::string{spec.label}, false, spec.label);
                    context.TableColumn();
                    context.Text(spec.label);
                    for (const Vector3Channel &channel : channels)
                    {
                        const reflection::ReflectionPropertyDescriptor &descriptor =
                            *channel.descriptor;
                        const gameplay::PropertyValueSnapshot &property = *channel.snapshot;
                        grouped_properties.push_back(descriptor.id);
                        context.TableColumn();

                        const ActorEditorPropertyKey key{
                            actor.actor, component.component, descriptor.id};
                        const ActorPropertyWidgetPolicy policy =
                            ResolveActorPropertyWidget(descriptor, property);
                        const bool pending = model.IsPropertyPending(key);
                        const bool editable = policy.editable && !pending &&
                            policy.kind == ActorPropertyWidgetKind::FloatingPoint;
                        const double *const source = property.value.TryGet<double>();
                        if (!editable || source == nullptr)
                        {
                            numeric_drafts.erase(key);
                            context.Text(FormatReflectionValue(property.value),
                                policy.editable || pending ? ui::UiTextRole::Muted
                                                           : ui::UiTextRole::Warning);
                            continue;
                        }

                        auto [draft, inserted] = numeric_drafts.try_emplace(
                            key, reflection::ReflectionValue{*source});
                        (void)inserted;
                        double value = draft->second.TryGet<double>() != nullptr
                            ? *draft->second.TryGet<double>() : *source;
                        std::string control_id = MakeActorInspectorPropertyControlId(
                            actor.actor, component.component, descriptor.id);
                        control_id += ".vector";
                        const auto edit = context.NumericInput<double>(
                            PropertyControl(control_id, descriptor, true), value,
                            descriptor.metadata.minimum, descriptor.metadata.maximum,
                            reflection::ReflectionFloatingPointMetadataStep(
                                descriptor.metadata.step));
                        numeric_control_active = edit.active || numeric_control_active;
                        draft->second = reflection::ReflectionValue{edit.value};
                        if (edit.committed)
                        {
                            if (edit.value != *source)
                                Submit(model, actor, component, descriptor,
                                       reflection::ReflectionValue{edit.value});
                            numeric_drafts.erase(key);
                        }
                    }
                }
            });

            return numeric_control_active;
        }
    }

    bool ActorInspectorView::Draw(::kpengine::editor::ui::UiContext &context)
    {
        const auto snapshot = model_.GetSnapshot();
        const auto selection = model_.GetSelection();
        if (last_actor_ != selection)
        {
            numeric_drafts_.clear();
            last_actor_ = selection;
        }
        if (!snapshot || !selection)
        {
            numeric_drafts_.clear();
            context.Text("Select an actor in World Outliner", ui::UiTextRole::Muted);
            return false;
        }

        const gameplay::ActorEditorSnapshot *const actor = model_.FindActor(*selection);
        if (actor == nullptr)
        {
            numeric_drafts_.clear();
            context.Text("Select an actor in World Outliner", ui::UiTextRole::Muted);
            return false;
        }

        const std::string actor_handle = std::to_string(actor->actor.id) + ":" +
            std::to_string(actor->actor.generation);
        context.Text(actor->display_name.empty() ? "Actor" : actor->display_name,
                     ui::UiTextRole::Accent);
        context.Text("Handle " + actor_handle + "  State " +
                     std::to_string(static_cast<unsigned int>(actor->state)),
                     ui::UiTextRole::Muted);
        if (snapshot->truncated || snapshot->omitted.components != 0 ||
            snapshot->omitted.properties != 0)
        {
            context.Text("Snapshot omissions: components " +
                std::to_string(snapshot->omitted.components) + ", properties " +
                std::to_string(snapshot->omitted.properties), ui::UiTextRole::Warning);
        }

        const reflection::IReflectionCatalog *const catalog = model_.GetCatalog();
        if (catalog == nullptr)
        {
            context.Text("Reflection catalog unavailable", ui::UiTextRole::Warning);
            return false;
        }

        bool numeric_control_active = false;
        const std::vector<ui::UiTableColumn> columns{{"Property", 180.0F}, {"Value", 0.0F}};
        for (const gameplay::ComponentEditorSnapshot &component : actor->components)
        {
            const reflection::ReflectionTypeDescriptor *const type =
                component.type.IsValid() ? catalog->FindType(component.type) : nullptr;
            std::string section = type != nullptr ? ShortTypeName(type->name)
                                                  : "Unreflected Component";
            section += "  [" + std::to_string(component.component.value) + "]";
            if (component.is_root)
                section += "  Root";
            context.Section(section);
            if (type == nullptr)
            {
                context.Text(component.diagnostic.empty()
                    ? "Component type is unavailable" : component.diagnostic,
                    ui::UiTextRole::Warning);
                continue;
            }

            std::vector<reflection::ReflectionPropertyId> grouped_vector_properties;
            const bool has_transform_vectors = std::any_of(
                kTransformVectors.begin(), kTransformVectors.end(),
                [&](const Vector3PropertySpec &spec)
                {
                    return std::all_of(spec.channels.begin(), spec.channels.end(),
                        [&](const std::string_view channel_name)
                        {
                            const Vector3Channel channel = FindVector3Channel(
                                component, *catalog, channel_name);
                            return channel.descriptor != nullptr && channel.snapshot != nullptr;
                        });
                });
            if (has_transform_vectors)
            {
                numeric_control_active = DrawVector3Properties(
                    context, model_, *actor, component, *catalog, numeric_drafts_,
                    grouped_vector_properties) ||
                    numeric_control_active;
            }

            const std::string table_id = "gameplay.inspector.component." +
                actor_handle + "." + std::to_string(component.component.value);
            const float table_height = std::max(80.0F, context.AvailableContent().y - 90.0F);
            context.Table(table_id, columns, table_height, false, [&]
            {
                for (const gameplay::PropertyValueSnapshot &property : component.properties)
                {
                    if (ContainsProperty(grouped_vector_properties, property.property))
                        continue;
                    const reflection::ReflectionPropertyDescriptor *const descriptor =
                        catalog->FindProperty(component.type, property.property);
                    if (descriptor == nullptr)
                    {
                        context.TableRow(table_id + ".unknown." +
                            std::to_string(property.property.value));
                        context.TableColumn();
                        context.Text("Unknown property " +
                            std::to_string(property.property.value), ui::UiTextRole::Warning);
                        context.TableColumn();
                        context.Text(property.diagnostic, ui::UiTextRole::Muted);
                        continue;
                    }

                    const std::string property_label = PropertyLabel(*descriptor);
                    const std::string control_id = MakeActorInspectorPropertyControlId(actor->actor,
                        component.component, descriptor->id);
                    context.TableRow(control_id + ".row", false, property_label);
                    context.TableColumn();
                    context.Text(property_label);
                    context.TableColumn();

                    const ActorEditorPropertyKey key{
                        actor->actor, component.component, descriptor->id};
                    const ActorPropertyWidgetPolicy policy =
                        ResolveActorPropertyWidget(*descriptor, property);
                    const bool pending = model_.IsPropertyPending(key);
                    const bool editable = policy.editable && !pending;
                    const std::string diagnostic = Diagnostic(policy, property, pending);
                    if (policy.kind == ActorPropertyWidgetKind::ReadOnly || !editable)
                    {
                        context.Text(FormatReflectionValue(property.value),
                            policy.editable || pending ? ui::UiTextRole::Muted
                                                       : ui::UiTextRole::Warning);
                        if (!diagnostic.empty())
                            context.Text(diagnostic, ui::UiTextRole::Muted);
                        numeric_drafts_.erase(key);
                        continue;
                    }

                    switch (policy.kind)
                    {
                    case ActorPropertyWidgetKind::ReadOnly:
                        break;
                    case ActorPropertyWidgetKind::Checkbox:
                    {
                        const bool value = property.value.TryGet<bool>() != nullptr &&
                            *property.value.TryGet<bool>();
                        const auto edit = context.Checkbox(
                            PropertyControl(control_id, *descriptor, true), value);
                        if (edit.changed)
                            Submit(model_, *actor, component, *descriptor,
                                   reflection::ReflectionValue{edit.value});
                        break;
                    }
                    case ActorPropertyWidgetKind::EnumCombo:
                    {
                        const std::string current = FormatReflectionValue(property.value);
                        std::vector<ui::UiChoice> choices;
                        bool has_current = false;
                        for (const reflection::ReflectionEnumOption &option :
                             descriptor->metadata.enum_options)
                        {
                            const std::string value = std::to_string(option.value);
                            has_current = has_current || value == current;
                            choices.push_back({value, option.label, ui::UiValue{value}});
                        }
                        if (!has_current)
                            choices.push_back({current, "Unknown (" + current + ")",
                                               ui::UiValue{current}});
                        const auto edit = context.Combo<std::string>(
                            PropertyControl(control_id, *descriptor, true), current,
                            std::move(choices));
                        if (edit.changed)
                        {
                            const std::int64_t selected = std::stoll(edit.value);
                            reflection::ReflectionValue value =
                                property.value.TryGet<std::uint64_t>() != nullptr
                                    ? reflection::ReflectionValue{static_cast<std::uint64_t>(selected)}
                                    : reflection::ReflectionValue{selected};
                            Submit(model_, *actor, component, *descriptor, std::move(value));
                        }
                        break;
                    }
                    case ActorPropertyWidgetKind::SignedInteger:
                    {
                        const std::int64_t *const source = property.value.TryGet<std::int64_t>();
                        if (source == nullptr)
                        {
                            context.Text("Invalid signed integer", ui::UiTextRole::Warning);
                            break;
                        }
                        auto [draft, inserted] = numeric_drafts_.try_emplace(key,
                            reflection::ReflectionValue{*source});
                        (void)inserted;
                        std::int64_t value = draft->second.TryGet<std::int64_t>() != nullptr
                            ? *draft->second.TryGet<std::int64_t>() : *source;
                        const auto edit = context.NumericInput<std::int64_t>(
                            PropertyControl(control_id, *descriptor, true), value,
                            reflection::ReflectionSignedIntegerMetadataValue(
                                descriptor->metadata.minimum),
                            reflection::ReflectionSignedIntegerMetadataValue(
                                descriptor->metadata.maximum),
                            reflection::ReflectionSignedIntegerMetadataStep(
                                descriptor->metadata.step));
                        numeric_control_active = edit.active || numeric_control_active;
                        draft->second = reflection::ReflectionValue{edit.value};
                        if (edit.committed)
                        {
                            if (edit.value != *source)
                                Submit(model_, *actor, component, *descriptor,
                                       reflection::ReflectionValue{edit.value});
                            numeric_drafts_.erase(key);
                        }
                        break;
                    }
                    case ActorPropertyWidgetKind::UnsignedInteger:
                    {
                        const std::uint64_t *const source = property.value.TryGet<std::uint64_t>();
                        if (source == nullptr)
                        {
                            context.Text("Invalid unsigned integer", ui::UiTextRole::Warning);
                            break;
                        }
                        auto [draft, inserted] = numeric_drafts_.try_emplace(key,
                            reflection::ReflectionValue{*source});
                        (void)inserted;
                        std::uint64_t value = draft->second.TryGet<std::uint64_t>() != nullptr
                            ? *draft->second.TryGet<std::uint64_t>() : *source;
                        const auto edit = context.NumericInput<std::uint64_t>(
                            PropertyControl(control_id, *descriptor, true), value,
                            reflection::ReflectionUnsignedIntegerMetadataValue(
                                descriptor->metadata.minimum),
                            reflection::ReflectionUnsignedIntegerMetadataValue(
                                descriptor->metadata.maximum),
                            reflection::ReflectionUnsignedIntegerMetadataStep(
                                descriptor->metadata.step));
                        numeric_control_active = edit.active || numeric_control_active;
                        draft->second = reflection::ReflectionValue{edit.value};
                        if (edit.committed)
                        {
                            if (edit.value != *source)
                                Submit(model_, *actor, component, *descriptor,
                                       reflection::ReflectionValue{edit.value});
                            numeric_drafts_.erase(key);
                        }
                        break;
                    }
                    case ActorPropertyWidgetKind::FloatingPoint:
                    {
                        const double *const source = property.value.TryGet<double>();
                        if (source == nullptr)
                        {
                            context.Text("Invalid floating point value", ui::UiTextRole::Warning);
                            break;
                        }
                        auto [draft, inserted] = numeric_drafts_.try_emplace(key,
                            reflection::ReflectionValue{*source});
                        (void)inserted;
                        double value = draft->second.TryGet<double>() != nullptr
                            ? *draft->second.TryGet<double>() : *source;
                        const auto edit = context.NumericInput<double>(
                            PropertyControl(control_id, *descriptor, true), value,
                            descriptor->metadata.minimum, descriptor->metadata.maximum,
                            reflection::ReflectionFloatingPointMetadataStep(
                                descriptor->metadata.step));
                        numeric_control_active = edit.active || numeric_control_active;
                        draft->second = reflection::ReflectionValue{edit.value};
                        if (edit.committed)
                        {
                            if (edit.value != *source)
                                Submit(model_, *actor, component, *descriptor,
                                       reflection::ReflectionValue{edit.value});
                            numeric_drafts_.erase(key);
                        }
                        break;
                    }
                    case ActorPropertyWidgetKind::String:
                    {
                        const std::string *const source = property.value.TryGet<std::string>();
                        std::string *const draft = model_.FindOrCreateStringDraft(key,
                            source != nullptr ? std::string_view{*source} : std::string_view{});
                        if (draft == nullptr)
                        {
                            context.Text("String draft budget exhausted", ui::UiTextRole::Warning);
                            break;
                        }
                        ui::UiControlDescriptor input = PropertyControl(control_id, *descriptor, true);
                        input.text_submit_on_enter = true;
                        input.text_revision = snapshot->revision;
                        const auto edit = context.TextInput(input, *draft);
                        *draft = edit.value;
                        if (edit.committed || edit.activated)
                            Submit(model_, *actor, component, *descriptor,
                                   reflection::ReflectionValue{*draft});
                        break;
                    }
                    }
                }
            });
        }
        return numeric_control_active;
    }
}
