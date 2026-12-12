#include "viewer_state.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

#include "asset/animation_import.h"

namespace kpengine::animation
{
    void ViewerState::Open(std::string source)
    {
        if (loading || source.empty())
            return;
        error.clear();
        requested_path_ = std::move(source);
        try
        {
            import_ = std::async(std::launch::async, [file = requested_path_] {
                const std::u8string_view utf8{reinterpret_cast<const char8_t *>(file.data()), file.size()};
                return std::make_shared<const Model>(ImportModel(std::filesystem::path(utf8)));
            });
            loading = true;
        }
        catch (const std::exception &e)
        {
            error = e.what();
        }
    }

    std::shared_ptr<const Model> ViewerState::PollImport()
    {
        if (!loading || import_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return {};
        loading = false;
        try
        {
            return import_.get();
        }
        catch (const std::exception &e)
        {
            error = e.what();
            return {};
        }
    }

    void ViewerState::Publish(std::shared_ptr<const Model> next)
    {
        model = std::move(next);
        path = std::move(requested_path_);
        error.clear();
        selected_node = model->bones.empty() ? -1 : static_cast<int>(model->bones.front().node);
        weight_bone = -1;
        SelectClip(model->clips.empty() ? -1 : 0);
        ResetCamera();
    }

    void ViewerState::SelectClip(int index)
    {
        clip = model && index >= 0 && static_cast<size_t>(index) < model->clips.size() ? index : -1;
        time = 0;
        playing = clip >= 0 && model->clips[clip].duration > 0;
    }

    void ViewerState::ResetCamera()
    {
        yaw = 0;
        pitch = 0;
        zoom = 1;
    }

    Matrix4f ViewerState::Update(float delta_seconds)
    {
        if (!model)
            return Matrix4f::Identity();
        if (playing && clip >= 0)
        {
            const float length = model->clips[clip].duration;
            time += speed * delta_seconds;
            if (time >= length)
            {
                playing = loop && length > 0;
                time = playing ? std::fmod(time, length) : length;
            }
        }
        EvaluatePose(*model, clip, time, pose);

        const auto &bounds = model->bounds;
        const Vector3f center = (bounds.min_ + bounds.max_) * 0.5f;
        const Vector3f half = (bounds.max_ - bounds.min_) * 0.5f;
        const float radius = std::max(half.Norm(), 1.e-4f);
        const float aspect = std::max(1.f, preview_width) / std::max(1.f, preview_height);
        constexpr float fov = 0.64f;
        const float fit = std::max({half.y_, half.x_ / aspect, radius * 0.4f});
        const float distance = (1.23f * fit / std::tan(fov * 0.5f) + half.z_) / zoom;
        const Vector3f direction{std::sin(yaw) * std::cos(pitch), std::sin(pitch),
                                 std::cos(yaw) * std::cos(pitch)};
        const auto view = Matrix4f::MakeCameraMatrix(center + direction * distance,
                                                     -direction, {0, 1, 0});
        const auto vp = Matrix4f::MakePerProjMatrix(fov, aspect, radius * 0.001f,
                                                    distance + 50 * radius) * view;
        projected_nodes.resize(pose.globals.size());
        for (size_t i = 0; i < pose.globals.size(); ++i)
        {
            const Vector4f p = vp * (pose.globals[i] * Vector4f{0, 0, 0, 1});
            projected_nodes[i] = p.w_ > 0 && std::abs(p.z_) <= p.w_
                ? Vector2f{0.5f + 0.5f * p.x_ / p.w_, 0.5f - 0.5f * p.y_ / p.w_}
                : Vector2f{-1, -1};
        }
        return vp;
    }
}
