#pragma once

#include <memory>
#include <string>
#include <vector>

#include "editor/ui/api/editor_ui/ui_types.h"

namespace kpengine::editor::ui
{
    class UiContext;
}

namespace kpengine::animation
{
    struct Model;
    struct ViewerState;

    class ViewerUI final
    {
    public:
        void Draw(editor::ui::UiContext &ui, ViewerState &state, editor::ui::UiImageId texture);

    private:
        void RefreshHierarchy(const ViewerState &state);
        void DrawImport(editor::ui::UiContext &ui, ViewerState &state);
        void DrawHierarchy(editor::ui::UiContext &ui, ViewerState &state);
        void DrawInspector(editor::ui::UiContext &ui, ViewerState &state);
        void DrawPreview(editor::ui::UiContext &ui, ViewerState &state, editor::ui::UiImageId texture,
                         editor::ui::UiVec2 extent);
        void DrawTimeline(editor::ui::UiContext &ui, ViewerState &state);
        void SelectNode(ViewerState &state, int node) const;

        std::weak_ptr<const Model> displayed_;
        std::string import_path_;
        std::string filter_;
        std::vector<int> visible_nodes_;
        std::vector<int> bone_by_node_;
        std::vector<int> parent_joint_;
        std::vector<int> depth_;
        bool show_skeleton_ = true;
        bool show_sidebar_ = false;
        bool scrubbing_ = false;
        bool was_playing_ = false;
        float initial_time_ = 0.0f;
        float initial_yaw_ = 0.0f;
        float initial_pitch_ = 0.0f;
        bool orbiting_ = false;
    };
}
