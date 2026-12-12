#ifndef KPENGINE_RUNTIME_RENDER_TEMPORAL_AA_STATIONARY_HISTORY_H
#define KPENGINE_RUNTIME_RENDER_TEMPORAL_AA_STATIONARY_HISTORY_H

#include <algorithm>
#include <cstdint>
#include <optional>

#include "render/render_camera.h"

namespace kpengine::render
{
    // Coverage may change with jitter even when the submitted scene did not.
    class TemporalAaStationaryHistory final
    {
    public:
        uint32_t BeginFrame(const CameraData &camera, uint64_t geometry_revision,
                            bool history_valid)
        {
            uint32_t samples = 0;
            if (history_valid && submitted_ && geometry_revision != 0 &&
                geometry_revision == submitted_->geometry_revision &&
                SameCamera(camera, submitted_->camera))
                samples = std::min(submitted_->samples + 1u, 64u);
            pending_ = State{camera, geometry_revision, samples};
            return samples;
        }

        void CommitFrame(bool submitted)
        {
            if (submitted && pending_) submitted_ = pending_;
            pending_.reset();
        }

        void Reset() noexcept
        {
            submitted_.reset();
            pending_.reset();
        }

    private:
        static bool SameCamera(const CameraData &a, const CameraData &b)
        {
            for (size_t row = 0; row < 4; ++row)
                for (size_t column = 0; column < 4; ++column)
                    if (!(a.view[row][column] == b.view[row][column]) ||
                        !(a.proj[row][column] == b.proj[row][column]))
                        return false;
            return true;
        }

        struct State
        {
            CameraData camera;
            uint64_t geometry_revision;
            uint32_t samples;
        };
        std::optional<State> submitted_, pending_;
    };
}

#endif
