#include "animation.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace kpengine::animation
{
    namespace
    {
        Vector3f Interpolate(const Vector3f &a, const Vector3f &b, float t)
        {
            return a * (1.0f - t) + b * t;
        }

        Quanternionf Interpolate(const Quanternionf &a, const Quanternionf &b, float t)
        {
            const float dot = a.w_ * b.w_ + a.x_ * b.x_ + a.y_ * b.y_ + a.z_ * b.z_;
            // q and -q describe the same orientation. Take the shorter arc.
            const float cost = std::abs(dot);
            float left = 1.0f - t;
            float right = t;
            if (cost < 0.9995f)
            {
                const float angle = std::acos(cost);
                const float inv_sine = 1.0f / std::sin(angle);
                left = std::sin(left * angle) * inv_sine;
                right = std::sin(right * angle) * inv_sine;
            }
            if (dot < 0.0f)
            {
                right = -right;
            }
            return Quanternionf{left * a.w_ + right * b.w_, left * a.x_ + right * b.x_,
                                left * a.y_ + right * b.y_, left * a.z_ + right * b.z_}
                .GetNormalizedQuat();
        }

        template <typename T>
        T Sample(const std::vector<Key<T>> &keys, float time, const T &fallback)
        {
            if (keys.empty())
            {
                return fallback;
            }
            const auto next = std::upper_bound(keys.begin(), keys.end(), time,
                [](float t, const Key<T> &key) { return t < key.time; });
            if (next == keys.begin())
            {
                return keys.front().value;
            }
            const auto &previous = *(next - 1);
            if (next == keys.end() || previous.step)
            {
                return previous.value;
            }
            return Interpolate(previous.value, next->value,
                               (time - previous.time) / (next->time - previous.time));
        }

        Matrix4f SampleLocal(const Track &track, const Node &node, float time)
        {
            const auto p = Sample(track.translations, time, node.translation);
            const auto s = Sample(track.scales, time, node.scale);
            const auto q = Sample(track.rotations, time, node.rotation);
            // T * R * S without an intermediate Euler representation.
            const float x = q.x_, y = q.y_, z = q.z_, w = q.w_;
            return Matrix4f{
                (1 - 2 * (y * y + z * z)) * s.x_, 2 * (x * y - z * w) * s.y_, 2 * (x * z + y * w) * s.z_, p.x_,
                2 * (x * y + z * w) * s.x_, (1 - 2 * (x * x + z * z)) * s.y_, 2 * (y * z - x * w) * s.z_, p.y_,
                2 * (x * z - y * w) * s.x_, 2 * (y * z + x * w) * s.y_, (1 - 2 * (x * x + y * y)) * s.z_, p.z_,
                0, 0, 0, 1};
        }
    }

    void EvaluatePose(const Model &model, int clip, float seconds, Pose &pose)
    {
        if (clip < -1 || (clip >= 0 && static_cast<std::size_t>(clip) >= model.clips.size()) ||
            !std::isfinite(seconds))
        {
            throw std::invalid_argument("Invalid animation clip or time");
        }
        pose.locals.resize(model.nodes.size());
        pose.globals.resize(model.nodes.size());
        pose.skin.resize(model.bones.size());
        for (std::size_t i = 0; i < model.nodes.size(); ++i)
        {
            pose.locals[i] = model.nodes[i].local_bind;
        }
        if (clip >= 0)
        {
            const auto &animation = model.clips[clip];
            const float time = std::clamp(seconds, 0.0f, animation.duration);
            for (const Track &track : animation.tracks)
            {
                pose.locals[track.node] = SampleLocal(track, model.nodes[track.node], time);
            }
        }
        for (std::size_t i = 0; i < model.nodes.size(); ++i)
        {
            const int parent = model.nodes[i].parent;
            pose.globals[i] = parent < 0 ? pose.locals[i] : pose.globals[parent] * pose.locals[i];
        }
        // A draw uses the model transform directly, with no separate mesh-node transform.
        for (std::size_t i = 0; i < model.bones.size(); ++i)
        {
            const auto &bone = model.bones[i];
            pose.skin[i] = pose.globals[bone.node] * bone.inverse_bind;
        }
    }
}
