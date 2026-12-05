#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include "render/gi/hierarchical_depth.h"
#include "math/math_header.h"

namespace kpengine::render
{
    struct RenderSceneFrameInput;

    enum class GiHistoryReset : uint32_t
    { None, Initial, Extent, Settings, Scene, Camera, Rejected, Disabled };

    struct TemporalIrradianceSettings
    {
        bool enabled = true;
        bool rotate_sequence = true;
        uint32_t max_samples = 16;
        float history_weight = .9f;
        bool operator==(const TemporalIrradianceSettings &) const = default;
        bool Valid() const noexcept
        { return max_samples >= 1 && max_samples <= 16 && std::isfinite(history_weight) && history_weight >= 0 && history_weight <= .9f; }
    };

    struct GiSceneRevision
    {
        uint64_t world = 0, materials = 0, lights = 0, environment = 0;
        uint64_t geometry = 0;
        bool operator==(const GiSceneRevision &) const = default;
    };

    GiSceneRevision BuildGiSceneRevision(const RenderSceneFrameInput &, uint64_t material_revision);

    inline Vector2f GiPreviousReceiverUv(Vector2f current, Vector2f motion,
        Vector2f current_jitter, Vector2f previous_jitter) noexcept
    { return current - current_jitter + motion + previous_jitter; }

    inline bool GiCompatibleHistoryTap(float expected_previous_depth, float stored_previous_depth,
        float normal_agreement, float plane_distance, bool identity_matches) noexcept
    {
        return identity_matches && std::isfinite(expected_previous_depth) && std::isfinite(stored_previous_depth) &&
            std::isfinite(normal_agreement) && std::isfinite(plane_distance) && expected_previous_depth > 0 && stored_previous_depth > 0 &&
            std::abs(expected_previous_depth - stored_previous_depth) <= std::max(.02f, expected_previous_depth * .005f) &&
            normal_agreement >= .9f && std::abs(plane_distance) <= std::max(.03f, expected_previous_depth * .005f);
    }

    inline Vector2f GiHistoryGridPosition(Vector2f full_uv, uint32_t width, uint32_t height) noexcept
    { return {full_uv.x_ * float(width) * .5f - .5f, full_uv.y_ * float(height) * .5f - .5f}; }

    inline float GiHistoryBlend(float age, float max_weight, float tap_weight, float coverage, float motion_pixels, float unexpected_change) noexcept
    {
        if (age <= 0 || !std::isfinite(age)) return 0;
        return std::min(std::clamp(max_weight, 0.f, .9f), age / (age + 1)) * std::clamp(tap_weight, 0.f, 1.f) *
            (.9f + .1f * std::clamp(coverage, 0.f, 1.f)) * std::exp(-std::max(0.f, motion_pixels) / 32.f) *
            std::exp(-2.f * std::max(0.f, unexpected_change));
    }

    class GiSubmittedHistory final
    {
    public:
        void BeginFrame(GiSceneRevision revision, TemporalIrradianceSettings settings, bool camera_valid) noexcept
        {
            pending_ = false;
            if (revision_.world != revision.world || revision_.materials != revision.materials ||
                revision_.lights != revision.lights || revision_.environment != revision.environment)
                Invalidate(GiHistoryReset::Scene);
            else if (valid_ && revision_.geometry != revision.geometry)
                geometry_reactive_frames_ = 4;
            if (settings_ != settings) Invalidate(GiHistoryReset::Settings);
            revision_ = revision; settings_ = settings;
            if (!settings.enabled) Invalidate(GiHistoryReset::Disabled);
            else if (!camera_valid) Invalidate(GiHistoryReset::Camera);
        }
        void Invalidate(GiHistoryReset reason) noexcept
        {
            if (valid_ || pending_) ++reset_count_;
            valid_ = pending_ = false; reset_ = reason;
            geometry_reactive_frames_ = 0;
        }
        void Recorded() noexcept { pending_ = true; }
        void Commit(bool submitted) noexcept
        {
            if (!submitted) { Invalidate(GiHistoryReset::Rejected); return; }
            if (!pending_) return;
            read_ = 1 - read_; valid_ = settings_.enabled; pending_ = false;
            if (settings_.rotate_sequence) phase_ = (phase_ + 1) % 1024;
            if (geometry_reactive_frames_) --geometry_reactive_frames_;
            ++submitted_frames_; reset_ = settings_.enabled ? GiHistoryReset::None : GiHistoryReset::Disabled;
        }
        bool Valid() const noexcept { return valid_; }
        uint32_t ReadIndex() const noexcept { return read_; }
        uint32_t WriteIndex() const noexcept { return 1 - read_; }
        uint32_t Phase() const noexcept { return settings_.rotate_sequence ? phase_ : 0; }
        uint64_t ResetCount() const noexcept { return reset_count_; }
        uint64_t SubmittedFrames() const noexcept { return submitted_frames_; }
        GiHistoryReset ResetReason() const noexcept { return reset_; }
        const TemporalIrradianceSettings &Settings() const noexcept { return settings_; }
        uint32_t GeometryReactiveFrames() const noexcept { return geometry_reactive_frames_; }
        float HistoryWeight() const noexcept
        { return geometry_reactive_frames_ ? std::min(.5f, settings_.history_weight) : settings_.history_weight; }
        static uint64_t PayloadBytes(uint32_t width, uint32_t height) noexcept
        {
            return HierarchicalDepth::SupportedExtent(width, height)
                ? uint64_t{(width + 1) / 2} * ((height + 1) / 2) * 56 : 0;
        }
    private:
        GiSceneRevision revision_{};
        TemporalIrradianceSettings settings_{};
        uint32_t read_ = 0, phase_ = 0;
        uint32_t geometry_reactive_frames_ = 0;
        uint64_t reset_count_ = 0, submitted_frames_ = 0;
        bool valid_ = false, pending_ = false;
        GiHistoryReset reset_ = GiHistoryReset::Initial;
    };
}
