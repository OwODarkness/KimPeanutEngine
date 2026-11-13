#include "editor/scene/scene_transform_gizmo.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "runtime/gameplay/editor/actor_editor_model.h"
#include "gameplay/editor_bridge/gameplay_editor_bridge_types.h"
#include "reflection/i_reflection_catalog.h"
#include "runtime/render/render_system.h"

namespace
{
    constexpr float kAxisPixels = 76.0f;
    constexpr float kAxisHitPixels = 11.0f;
    constexpr float kMinWorldAxisLength = 0.05f;
    constexpr float kMaxWorldAxisLength = 100.0f;
    constexpr float kEpsilon = 0.0001f;

    using kpengine::editor::ui::UiColor;
    using kpengine::editor::ui::UiVec2;

    constexpr UiColor kAxisColors[3] = {
        {235.0F / 255.0F, 72.0F / 255.0F, 72.0F / 255.0F, 1.0F},
        {80.0F / 255.0F, 220.0F / 255.0F, 120.0F / 255.0F, 1.0F},
        {80.0F / 255.0F, 145.0F / 255.0F, 255.0F / 255.0F, 1.0F},
    };

    float Dot(const UiVec2 &lhs, const UiVec2 &rhs)
    {
        return lhs.x * rhs.x + lhs.y * rhs.y;
    }

    float Length(const UiVec2 &value)
    {
        return std::sqrt(Dot(value, value));
    }

    UiVec2 Normalize(const UiVec2 &value)
    {
        const float length = Length(value);
        return length > kEpsilon ? UiVec2{value.x / length, value.y / length} : UiVec2{};
    }

    float DistanceToSegment(const UiVec2 &point, const UiVec2 &start, const UiVec2 &end)
    {
        const UiVec2 segment{end.x - start.x, end.y - start.y};
        const float squared_length = Dot(segment, segment);
        if (squared_length <= kEpsilon)
        {
            return Length(UiVec2{point.x - start.x, point.y - start.y});
        }
        const UiVec2 offset{point.x - start.x, point.y - start.y};
        const float t = std::clamp(Dot(offset, segment) / squared_length, 0.0f, 1.0f);
        const UiVec2 closest{start.x + segment.x * t, start.y + segment.y * t};
        return Length(UiVec2{point.x - closest.x, point.y - closest.y});
    }

    int HandleIndex(kpengine::editor::scene::TransformGizmo::Handle handle)
    {
        switch (handle)
        {
        case kpengine::editor::scene::TransformGizmo::Handle::X:
            return 0;
        case kpengine::editor::scene::TransformGizmo::Handle::Y:
            return 1;
        case kpengine::editor::scene::TransformGizmo::Handle::Z:
            return 2;
        case kpengine::editor::scene::TransformGizmo::Handle::None:
        default:
            return -1;
        }
    }
}

namespace kpengine::editor::scene
{
    TransformGizmo::TransformGizmo(::kpengine::editor::ActorEditorModel &model,
                                   render::RenderSystem &render_system)
        : model_(model), render_system_(render_system)
    {
    }

    std::optional<TransformGizmo::Target> TransformGizmo::BuildTarget() const
    {
        const std::optional<gameplay::ActorHandle> selection = model_.GetSelection();
        if (!selection.has_value())
        {
            return std::nullopt;
        }

        const gameplay::ActorEditorSnapshot *const actor = model_.FindActor(*selection);
        const reflection::IReflectionCatalog *const catalog = model_.GetCatalog();
        if (actor == nullptr || catalog == nullptr)
        {
            return std::nullopt;
        }

        const std::optional<gameplay::ComponentInstanceId> root_id = actor->root_component;
        const gameplay::ComponentEditorSnapshot *component = nullptr;
        for (const gameplay::ComponentEditorSnapshot &candidate : actor->components)
        {
            if ((root_id.has_value() && candidate.component == *root_id) ||
                (!root_id.has_value() && candidate.is_root))
            {
                component = &candidate;
                break;
            }
        }
        if (component == nullptr)
        {
            return std::nullopt;
        }

        const reflection::ReflectionTypeDescriptor *const type =
            catalog->FindType(component->type);
        if (type == nullptr)
        {
            return std::nullopt;
        }

        constexpr std::array<const char *, 3> kLocationNames = {
            "transform.location.x", "transform.location.y", "transform.location.z"};
        Target target{};
        target.actor = actor->actor;
        target.component = component->component;
        target.type = component->type;
        for (std::size_t axis = 0; axis < kLocationNames.size(); ++axis)
        {
            const auto property = std::find_if(
                type->properties.begin(), type->properties.end(),
                [name = kLocationNames[axis]](const reflection::ReflectionPropertyDescriptor &candidate)
                { return candidate.name == name; });
            if (property == type->properties.end())
            {
                return std::nullopt;
            }
            const auto value = std::find_if(
                component->properties.begin(), component->properties.end(),
                [id = property->id](const gameplay::PropertyValueSnapshot &candidate)
                { return candidate.property == id && candidate.status == reflection::ReflectionResultStatus::Success; });
            if (value == component->properties.end())
            {
                return std::nullopt;
            }
            const std::optional<float> location =
                reflection::ConvertReflectionValue<float>(value->value);
            if (!location.has_value() || !std::isfinite(*location))
            {
                return std::nullopt;
            }
            target.channels[axis] = {property->id, *location};
            target.location[axis] = *location;
        }
        return target;
    }

    std::optional<ui::UiVec2> TransformGizmo::Project(
        const Vector3f &point, const ui::UiRect &image_bounds, float aspect) const
    {
        const std::optional<Vector3f> ndc = render_system_.ProjectScenePoint(point, aspect);
        if (!ndc.has_value() || ndc->z_ < -1.0f || ndc->z_ > 1.0f)
        {
            return std::nullopt;
        }
        const float width = image_bounds.max.x - image_bounds.min.x;
        const float height = image_bounds.max.y - image_bounds.min.y;
        return ui::UiVec2{image_bounds.min.x + (ndc->x_ + 1.0f) * 0.5f * width,
                          image_bounds.min.y + (1.0f - ndc->y_) * 0.5f * height};
    }

    TransformGizmo::Handle TransformGizmo::HitTest(
        const ui::UiVec2 &mouse, const ui::UiVec2 &pivot,
        const std::array<ProjectedAxis, 3> &axes) const
    {
        float closest = kAxisHitPixels;
        Handle result = Handle::None;
        for (std::size_t axis = 0; axis < axes.size(); ++axis)
        {
            const float distance = DistanceToSegment(mouse, pivot, axes[axis].end);
            if (distance < closest)
            {
                closest = distance;
                result = static_cast<Handle>(static_cast<uint8_t>(Handle::X) + axis);
            }
        }
        return result;
    }

    void TransformGizmo::DrawAxis(
        std::vector<ui::UiCanvasPrimitive> &primitives, const ui::UiRect &canvas_bounds,
        const ui::UiVec2 &pivot, const ProjectedAxis &axis, const ui::UiColor color,
        const bool highlighted) const
    {
        const float canvas_width = canvas_bounds.max.x - canvas_bounds.min.x;
        const float canvas_height = canvas_bounds.max.y - canvas_bounds.min.y;
        if (canvas_width <= 0.0f || canvas_height <= 0.0f) return;
        const auto normalized = [&canvas_bounds, canvas_width, canvas_height](const ui::UiVec2 p)
        {
            return ui::UiVec2{(p.x - canvas_bounds.min.x) / canvas_width,
                              (p.y - canvas_bounds.min.y) / canvas_height};
        };
        const float shaft_length = std::max(0.0f, axis.length_pixels - 11.0f);
        const ui::UiVec2 shaft_end{pivot.x + axis.direction.x * shaft_length,
                                   pivot.y + axis.direction.y * shaft_length};
        const ui::UiVec2 perpendicular{-axis.direction.y, axis.direction.x};
        const ui::UiVec2 base{axis.end.x - axis.direction.x * 10.0f,
                              axis.end.y - axis.direction.y * 10.0f};
        const ui::UiVec2 left{base.x + perpendicular.x * 5.0f, base.y + perpendicular.y * 5.0f};
        const ui::UiVec2 right{base.x - perpendicular.x * 5.0f, base.y - perpendicular.y * 5.0f};
        if (highlighted)
        {
            primitives.push_back({.kind = ui::UiCanvasPrimitiveKind::Line,
                .first = normalized(pivot), .second = normalized(shaft_end),
                .color = {1.0F, 245.0F / 255.0F, 190.0F / 255.0F, 0.62F}, .thickness = 7.0F,
                .emission_strength = 0.65F});
        }
        primitives.push_back({.kind = ui::UiCanvasPrimitiveKind::Line,
            .first = normalized(pivot), .second = normalized(shaft_end),
            .color = color, .thickness = highlighted ? 4.5F : 3.5F,
            .emission_strength = highlighted ? 0.3F : 0.12F});
        primitives.push_back({.kind = ui::UiCanvasPrimitiveKind::Triangle,
            .first = normalized(axis.end), .second = normalized(left), .color = color,
            .third = normalized(right)});
    }

    bool TransformGizmo::Commit(const Target &target, float value)
    {
        const int axis = HandleIndex(active_handle_);
        if (axis < 0 || std::fabs(drag_delta_) <= kEpsilon)
        {
            return false;
        }

        const ActorEditorPropertyKey key{target.actor, target.component,
                                         target.channels[axis].property};
        if (model_.IsPropertyPending(key))
        {
            return false;
        }

        const gameplay::PropertyEditSubmission submission = model_.SubmitPropertyEdit(
            target.actor, target.component, target.type, target.channels[axis].property,
            reflection::ReflectionValue{static_cast<double>(value)});
        if (!submission.IsQueued())
        {
            return false;
        }

        last_submitted_value_ = value;
        has_submitted_value_ = true;
        return true;
    }

    void TransformGizmo::ResetInteraction() noexcept
    {
        active_handle_ = Handle::None;
        active_actor_ = {};
        drag_target_.reset();
        drag_start_mouse_ = {};
        drag_axis_direction_ = {};
        drag_axis_pixels_ = 1.0f;
        drag_start_value_ = 0.0f;
        drag_delta_ = 0.0f;
        drag_axis_length_ = 1.0f;
        last_submitted_value_ = 0.0f;
        has_submitted_value_ = false;
        release_requested_ = false;
    }

    std::vector<ui::UiCanvasPrimitive> TransformGizmo::BuildOverlay(
        const ui::UiCanvasResult &input, const ui::UiRect &canvas_bounds,
        const ui::UiRect &image_bounds, const graphics::RenderTargetView &view,
        bool &consumed_pointer)
    {
        std::vector<ui::UiCanvasPrimitive> primitives;
        consumed_pointer = active_handle_ != Handle::None;
        const float image_width = image_bounds.max.x - image_bounds.min.x;
        const float image_height = image_bounds.max.y - image_bounds.min.y;
        const float canvas_width = canvas_bounds.max.x - canvas_bounds.min.x;
        const float canvas_height = canvas_bounds.max.y - canvas_bounds.min.y;
        if (image_width <= 0.0f || image_height <= 0.0f || canvas_width <= 0.0f ||
            canvas_height <= 0.0f || !view.IsValid() || input.cancelled)
        {
            ResetInteraction();
            return primitives;
        }

        const std::optional<Target> target = BuildTarget();
        if (!target.has_value())
        {
            ResetInteraction();
            return primitives;
        }
        if (active_handle_ != Handle::None &&
            (!drag_target_.has_value() || !(active_actor_ == target->actor) ||
             drag_target_->component != target->component ||
             drag_target_->type != target->type))
        {
            ResetInteraction();
        }

        const bool was_active = active_handle_ != Handle::None;

        Vector3f display_location =
            drag_target_.has_value() && active_handle_ != Handle::None
                ? drag_target_->location
                : target->location;
        const int active_axis = HandleIndex(active_handle_);
        if (active_axis >= 0)
        {
            const Vector3f direction = active_axis == 0
                                           ? Vector3f{1.0f, 0.0f, 0.0f}
                                           : active_axis == 1 ? Vector3f{0.0f, 1.0f, 0.0f}
                                                              : Vector3f{0.0f, 0.0f, 1.0f};
            display_location += direction * drag_delta_;
        }

        const float aspect = image_width / image_height;
        const std::optional<ui::UiVec2> pivot = Project(display_location, image_bounds, aspect);
        if (!pivot.has_value())
        {
            return primitives;
        }

        const std::array<Vector3f, 3> directions = {
            Vector3f{1.0f, 0.0f, 0.0f}, Vector3f{0.0f, 1.0f, 0.0f}, Vector3f{0.0f, 0.0f, 1.0f}};
        float world_length = 1.0f;
        if (const std::optional<ui::UiVec2> one_unit =
                Project(display_location + directions[0], image_bounds, aspect))
        {
            const float pixels_per_world = Length(ui::UiVec2{one_unit->x - pivot->x,
                                                              one_unit->y - pivot->y});
            if (pixels_per_world > kEpsilon)
            {
                world_length = std::clamp(kAxisPixels / pixels_per_world,
                                          kMinWorldAxisLength, kMaxWorldAxisLength);
            }
        }
        if (active_axis >= 0 && drag_axis_length_ > kEpsilon)
        {
            world_length = drag_axis_length_;
        }

        std::array<ProjectedAxis, 3> axes{};
        for (std::size_t axis = 0; axis < directions.size(); ++axis)
        {
            const std::optional<ui::UiVec2> endpoint =
                Project(display_location + directions[axis] * world_length,
                        image_bounds, aspect);
            if (!endpoint.has_value())
            {
                return primitives;
            }
            const ui::UiVec2 delta{endpoint->x - pivot->x, endpoint->y - pivot->y};
            axes[axis] = {*endpoint, Normalize(delta), Length(delta)};
        }

        const ui::UiVec2 mouse = input.pointer_position;
        const bool mouse_in_image = mouse.x >= image_bounds.min.x &&
                                    mouse.x <= image_bounds.max.x &&
                                    mouse.y >= image_bounds.min.y &&
                                    mouse.y <= image_bounds.max.y;
        const Handle hovered = mouse_in_image ? HitTest(mouse, *pivot, axes) : Handle::None;

        if (active_handle_ == Handle::None && hovered != Handle::None &&
            input.pressed)
        {
            active_handle_ = hovered;
            active_actor_ = target->actor;
            drag_target_ = *target;
            drag_start_mouse_ = mouse;
            const int axis = HandleIndex(active_handle_);
            drag_start_value_ = target->channels[axis].value;
            drag_delta_ = 0.0f;
            drag_axis_length_ = world_length;
            drag_axis_direction_ = axes[axis].direction;
            drag_axis_pixels_ = axes[axis].length_pixels;
            last_submitted_value_ = drag_start_value_;
            has_submitted_value_ = false;
            release_requested_ = false;
        }

        if (active_handle_ != Handle::None)
        {
            const int axis = HandleIndex(active_handle_);
            if (!release_requested_)
            {
                const ui::UiVec2 mouse_delta{mouse.x - drag_start_mouse_.x,
                                             mouse.y - drag_start_mouse_.y};
                drag_delta_ = Dot(mouse_delta, drag_axis_direction_) /
                              std::max(drag_axis_pixels_, 1.0f) * drag_axis_length_;
            }

            // The editor bridge is intentionally asynchronous. Submit the latest value
            // whenever the previous value has been consumed by Runtime, so the rendered
            // mesh follows the drag without allowing an unbounded command queue.
            if (drag_target_.has_value() && std::fabs(drag_delta_) > kEpsilon)
            {
                const float desired_value = drag_start_value_ + drag_delta_;
                if (!has_submitted_value_ ||
                    std::fabs(desired_value - last_submitted_value_) > kEpsilon)
                {
                    (void)Commit(*drag_target_, desired_value);
                }
            }
            if (input.released)
            {
                release_requested_ = true;
            }

            if (release_requested_ && drag_target_.has_value())
            {
                const float final_value = drag_start_value_ + drag_delta_;
                const int final_axis = HandleIndex(active_handle_);
                const ActorEditorPropertyKey key{
                    drag_target_->actor, drag_target_->component,
                    drag_target_->channels[final_axis].property};
                if (std::fabs(drag_delta_) <= kEpsilon ||
                    (!model_.IsPropertyPending(key) &&
                     has_submitted_value_ &&
                     std::fabs(final_value - last_submitted_value_) <= kEpsilon))
                {
                    ResetInteraction();
                }
            }
        }

        const auto normalized = [&canvas_bounds, canvas_width, canvas_height](const ui::UiVec2 p)
        {
            return ui::UiVec2{(p.x - canvas_bounds.min.x) / canvas_width,
                              (p.y - canvas_bounds.min.y) / canvas_height};
        };
        const ui::UiVec2 pivot_min = normalized({pivot->x - 6.0f, pivot->y - 6.0f});
        const ui::UiVec2 pivot_max = normalized({pivot->x + 6.0f, pivot->y + 6.0f});
        primitives.push_back({.kind = ui::UiCanvasPrimitiveKind::FilledRect,
            .first = pivot_min, .second = pivot_max,
            .color = {35.0F / 255.0F, 35.0F / 255.0F, 42.0F / 255.0F, 0.9F},
            .radius = 2.0F});
        primitives.push_back({.kind = ui::UiCanvasPrimitiveKind::Rect,
            .first = pivot_min, .second = pivot_max,
            .color = {245.0F / 255.0F, 245.0F / 255.0F, 245.0F / 255.0F, 0.9F},
            .thickness = 1.0F, .radius = 2.0F});
        for (std::size_t axis = 0; axis < axes.size(); ++axis)
        {
            const Handle handle = static_cast<Handle>(static_cast<uint8_t>(Handle::X) + axis);
            DrawAxis(primitives, canvas_bounds, *pivot, axes[axis], kAxisColors[axis],
                     handle == hovered || handle == active_handle_);
        }
        consumed_pointer = was_active || active_handle_ != Handle::None || hovered != Handle::None;
        return primitives;
    }
}
