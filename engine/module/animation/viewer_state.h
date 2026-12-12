#pragma once

#include <future>
#include <memory>
#include <string>
#include <vector>

#include "runtime/animation.h"

namespace kpengine::animation
{
    // Owned by the viewer thread. The importer receives only a copy of its path.
    struct ViewerState
    {
        std::shared_ptr<const Model> model;
        Pose pose;
        std::string path;
        std::string error;
        bool loading = false;
        int clip = -1;
        int selected_node = -1;
        int weight_bone = -1;
        float time = 0;
        float speed = 1;
        bool playing = false;
        bool loop = true;
        float yaw = 0;
        float pitch = 0;
        float zoom = 1;
        float preview_width = 800;
        float preview_height = 620;
        std::vector<Vector2f> projected_nodes;

        void Open(std::string source);
        std::shared_ptr<const Model> PollImport();
        void Publish(std::shared_ptr<const Model> next);
        void SelectClip(int index);
        void ResetCamera();
        Matrix4f Update(float delta_seconds);

    private:
        std::string requested_path_;
        std::future<std::shared_ptr<const Model>> import_;
    };
}
