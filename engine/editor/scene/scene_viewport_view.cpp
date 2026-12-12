#include "editor/scene/scene_viewport_view.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

#include "editor/scene/scene_transform_gizmo.h"
#include "editor/ui/api/editor_ui/ui_backend.h"
#include "runtime/gameplay/editor/actor_editor_model.h"
#include "runtime/input/input_system.h"
#include "runtime/input/input_key.h"
#include "runtime/render/render_system.h"
#include "runtime/runtime_camera_control.h"
#include "runtime/window/window_system.h"

namespace
{
    kpengine::editor::ui::UiVec2 FitRenderTarget(
        const kpengine::graphics::RenderTargetView &view,
        const kpengine::editor::ui::UiVec2 available)
    {
        if (!view.IsValid() || available.x <= 0.0F || available.y <= 0.0F)
            return available;

        const float target_aspect = static_cast<float>(view.width) /
                                    static_cast<float>(view.height);
        if (available.x / available.y > target_aspect)
            return {available.y * target_aspect, available.y};
        return {available.x, available.x / target_aspect};
    }
}

namespace kpengine::editor::scene
{
    SceneViewportView::SceneViewportView(
        render::RenderSystem *render_system, WindowSystem *window_system,
        input::InputSystem *input_system,
        runtime::ISceneCameraControlSink *camera_control_sink,
        runtime::ISceneSelectionSink *scene_selection_sink,
        ActorEditorModel *actor_model,
        std::function<bool(ui::UiImageId, const graphics::RenderTargetView &)> register_image)
        : render_system_(render_system), register_image_(std::move(register_image)),
          window_system_(window_system),
          input_system_(input_system), camera_control_sink_(camera_control_sink),
          scene_selection_sink_(scene_selection_sink)
    {
        if (input_system_ != nullptr)
            key_listener_ = input_system_->AddKeyListener([this](const KeyEvent &event) {
                if (event.key == static_cast<int>(input::KeyboardKeyCode::V) &&
                    event.action == 1 && event.mods == 0)
                    view_toggle_pending_.store(true);
            });
        if (actor_model != nullptr && render_system_ != nullptr)
            transform_gizmo_ = std::make_unique<TransformGizmo>(*actor_model,
                                                                 *render_system_);
    }

    SceneViewportView::~SceneViewportView()
    {
        if (input_system_ != nullptr) input_system_->RemoveKeyListener(key_listener_);
        SetCameraCapture(false);
    }

    void SceneViewportView::Update(const bool visible)
    {
        if (!visible)
        {
            view_toggle_pending_.store(false);
            SetCameraCapture(false);
        }
    }

    void SceneViewportView::Draw(ui::UiContext &context, bool fullscreen)
    {
        const bool toggle_view = view_toggle_pending_.exchange(false);
        if (render_system_ == nullptr)
        {
            context.Text("Scene viewport unavailable.", ui::UiTextRole::Muted);
            return;
        }

        const ui::UiVec2 available = context.AvailableContent();
        if (available.x <= 0.0F || available.y <= 0.0F)
        {
            SetCameraCapture(false);
            return;
        }

        const auto scale = fullscreen ? context.Viewport().framebuffer_scale : ui::UiVec2{1, 1};
        render_system_->RequestSceneRenderTargetExtent(
            static_cast<std::uint32_t>(available.x * scale.x + 0.5f),
            static_cast<std::uint32_t>(available.y * scale.y + 0.5f));
        const graphics::RenderTargetView view = render_system_->GetSceneRenderTargetView();
        if (!view.IsValid())
        {
            SetCameraCapture(false);
            context.Text("Scene viewport is not ready for this graphics API.",
                         ui::UiTextRole::Muted);
            return;
        }

        const ui::UiVec2 image_size = FitRenderTarget(view, available);
        const ui::UiVec2 image_offset{(available.x - image_size.x) * 0.5F,
                                      (available.y - image_size.y) * 0.5F};
        const ui::UiImageId image_id = ui::StableUiImageId("scene.viewport.image");
        if (!register_image_ || !register_image_(image_id, view))
        {
            SetCameraCapture(false);
            context.Text("Scene viewport image is unavailable for this graphics API.",
                         ui::UiTextRole::Muted);
            return;
        }
        if (image_size.x <= 0.0F || image_size.y <= 0.0F)
        {
            SetCameraCapture(false);
            return;
        }

        bool gizmo_consumed_mouse = false;
        const ui::UiCanvasResult canvas = context.CanvasInteractive(
            {.id = "scene.viewport.canvas", .label = "Scene Viewport",
             .description = "Scene image; hover and press V for visualization; right click for camera; left click to select",
             .semantic_actions = {ui::UiActionKind::Select}},
            available,
            [this, image_id, image_size, image_offset, available, &view, fullscreen,
             &gizmo_consumed_mouse]
            (const ui::UiCanvasResult &input)
            {
                std::vector<ui::UiCanvasPrimitive> primitives{{
                    .kind = ui::UiCanvasPrimitiveKind::Image,
                    .first = {image_offset.x / available.x, image_offset.y / available.y},
                    .second = {(image_offset.x + image_size.x) / available.x,
                               (image_offset.y + image_size.y) / available.y},
                    .image = image_id}};
                if (fullscreen) return primitives;
                const ui::UiRect image_bounds{
                    {input.bounds.min.x + image_offset.x,
                     input.bounds.min.y + image_offset.y},
                    {input.bounds.min.x + image_offset.x + image_size.x,
                     input.bounds.min.y + image_offset.y + image_size.y}};
                if (transform_gizmo_ != nullptr)
                {
                    std::vector<ui::UiCanvasPrimitive> overlay =
                        transform_gizmo_->BuildOverlay(input, input.bounds, image_bounds,
                                                       view, gizmo_consumed_mouse);
                    primitives.insert(primitives.end(),
                                      std::make_move_iterator(overlay.begin()),
                                      std::make_move_iterator(overlay.end()));
                }
                const auto diagnostic = render_system_->GetGeometryDiagnosticInfo();
                if (diagnostic.triangles_available)
                    primitives.push_back({.kind = ui::UiCanvasPrimitiveKind::Text,
                        .first = {0.012F, 0.015F}, .color = {1.0F, 1.0F, 1.0F, 1.0F},
                        .text = diagnostic.requested == render::GeometryDiagnosticView::Clusters
                            ? "Clusters (fallback: gray) | V: Lit"
                            : diagnostic.requested == render::GeometryDiagnosticView::Triangles
                                ? (diagnostic.clusters_available ? "Triangles | V: Clusters" : "Triangles | V: Lit")
                                : "Lit | V: Triangles"});
                return primitives;
            });

        if (!fullscreen && toggle_view && (canvas.hovered || canvas.keyboard_focused) && !canvas.text_input_active)
        {
            const auto diagnostic = render_system_->GetGeometryDiagnosticInfo();
            if (diagnostic.triangles_available)
                render_system_->SetGeometryDiagnosticView(
                    diagnostic.requested == render::GeometryDiagnosticView::Lit
                        ? render::GeometryDiagnosticView::Triangles
                        : diagnostic.requested == render::GeometryDiagnosticView::Triangles && diagnostic.clusters_available
                            ? render::GeometryDiagnosticView::Clusters : render::GeometryDiagnosticView::Lit);
        }

        const ui::UiRect image_bounds{
            {canvas.bounds.min.x + image_offset.x, canvas.bounds.min.y + image_offset.y},
            {canvas.bounds.min.x + image_offset.x + image_size.x,
             canvas.bounds.min.y + image_offset.y + image_size.y}};
        const ui::UiVec2 pointer = canvas.pointer_position;
        const bool pointer_over_image = canvas.hovered &&
            pointer.x >= image_bounds.min.x && pointer.x <= image_bounds.max.x &&
            pointer.y >= image_bounds.min.y && pointer.y <= image_bounds.max.y;

        if (canvas.cancelled) SetCameraCapture(false);
        if (camera_capture_active_)
        {
            if (canvas.secondary_pressed) SetCameraCapture(false);
        }
        else if (pointer_over_image && canvas.secondary_pressed)
            SetCameraCapture(true);
        else if (!fullscreen && pointer_over_image && canvas.pressed && !gizmo_consumed_mouse)
            RequestScenePick(image_bounds, pointer, view);
    }

    void SceneViewportView::RequestScenePick(
        const ui::UiRect &image_bounds, const ui::UiVec2 pointer,
        const graphics::RenderTargetView &view) const
    {
        const float width = image_bounds.max.x - image_bounds.min.x;
        const float height = image_bounds.max.y - image_bounds.min.y;
        if (scene_selection_sink_ == nullptr || render_system_ == nullptr ||
            width <= 0.0F || height <= 0.0F || !view.IsValid())
            return;

        const float image_x = (pointer.x - image_bounds.min.x) / width;
        const float image_y = (pointer.y - image_bounds.min.y) / height;
        if (image_x < 0.0F || image_x > 1.0F || image_y < 0.0F || image_y > 1.0F)
            return;

        const float ndc_x = image_x * 2.0F - 1.0F;
        const float ndc_y = 1.0F - image_y * 2.0F;
        const float aspect = static_cast<float>(view.width) /
                             static_cast<float>(view.height);
        const std::optional<spatial::Ray> ray =
            render_system_->BuildSceneRay(ndc_x, ndc_y, aspect);
        if (ray) scene_selection_sink_->EnqueueScenePick(*ray);
    }

    void SceneViewportView::SetCameraCapture(const bool captured)
    {
        if (camera_capture_active_ == captured) return;

        camera_capture_active_ = captured;
        if (window_system_ != nullptr) window_system_->SetMouseCapture(captured);
        if (input_system_ != nullptr) input_system_->ResetCursorTracking();
        if (camera_control_sink_ != nullptr)
            camera_control_sink_->SetSceneCameraControlCaptured(captured);
    }
}
