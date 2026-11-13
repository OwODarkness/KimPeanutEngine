#ifndef KPENGINE_EDITOR_SCENE_TRANSFORM_GIZMO_H
#define KPENGINE_EDITOR_SCENE_TRANSFORM_GIZMO_H

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "base/handle.h"
#include "editor/ui/api/editor_ui/ui_types.h"
#include "gameplay/actor/actor_types.h"
#include "graphics/backend/common/render_target.h"
#include "math/math_header.h"
#include "reflection/reflection_types.h"

namespace kpengine::render
{
    class RenderSystem;
}

namespace kpengine::editor { class ActorEditorModel; }

namespace kpengine::editor::scene
{
    // Editor-owned translate tool. It consumes immutable actor snapshots and
    // submits value-only edits; it never holds Gameplay component pointers.
    class TransformGizmo final
    {
    public:
        enum class Handle : uint8_t
        {
            None,
            X,
            Y,
            Z,
        };

        TransformGizmo(::kpengine::editor::ActorEditorModel &model,
                       render::RenderSystem &render_system);
        TransformGizmo(const TransformGizmo &) = delete;
        TransformGizmo &operator=(const TransformGizmo &) = delete;
        TransformGizmo(TransformGizmo &&) = delete;
        TransformGizmo &operator=(TransformGizmo &&) = delete;

        // Builds toolkit-neutral primitives from the current Canvas input.
        // The caller uses consumed_pointer to keep scene picking below the gizmo.
        std::vector<ui::UiCanvasPrimitive> BuildOverlay(
            const ui::UiCanvasResult &input, const ui::UiRect &canvas_bounds,
            const ui::UiRect &image_bounds, const graphics::RenderTargetView &view,
            bool &consumed_pointer);

    private:
        struct Channel
        {
            reflection::ReflectionPropertyId property;
            float value = 0.0f;
        };

        struct Target
        {
            gameplay::ActorHandle actor;
            gameplay::ComponentInstanceId component;
            reflection::ReflectionTypeId type;
            Vector3f location{};
            std::array<Channel, 3> channels{};
        };

        struct ProjectedAxis
        {
            ui::UiVec2 end{};
            ui::UiVec2 direction{};
            float length_pixels = 0.0f;
        };

        std::optional<Target> BuildTarget() const;
        std::optional<ui::UiVec2> Project(const Vector3f &point,
                                      const ui::UiRect &image_bounds,
                                      float aspect) const;
        Handle HitTest(const ui::UiVec2 &mouse, const ui::UiVec2 &pivot,
                       const std::array<ProjectedAxis, 3> &axes) const;
        void DrawAxis(std::vector<ui::UiCanvasPrimitive> &primitives,
                      const ui::UiRect &canvas_bounds, const ui::UiVec2 &pivot,
                      const ProjectedAxis &axis, ui::UiColor color,
                      bool highlighted) const;
        bool Commit(const Target &target, float value);
        void ResetInteraction() noexcept;

        ::kpengine::editor::ActorEditorModel &model_;
        render::RenderSystem &render_system_;
        Handle active_handle_ = Handle::None;
        gameplay::ActorHandle active_actor_{};
        std::optional<Target> drag_target_;
        ui::UiVec2 drag_start_mouse_{};
        ui::UiVec2 drag_axis_direction_{};
        float drag_axis_pixels_ = 1.0f;
        float drag_start_value_ = 0.0f;
        float drag_delta_ = 0.0f;
        float drag_axis_length_ = 1.0f;
        float last_submitted_value_ = 0.0f;
        bool has_submitted_value_ = false;
        bool release_requested_ = false;
    };
}

#endif
