#pragma once
#include <array>
#include <cstdint>
#include <vector>
#include "render/gi/temporal_irradiance.h"

namespace kpengine::render
{
    struct WorldIrradianceSettings
    {
        Vector3f origin{-15.5f, .1f, -15.5f};
        float spacing = 1, distance = 20, hysteresis = .8f, normal_bias = .1f, view_bias = .05f;
        uint32_t updates = 512, rays = 128, max_age = 120;
        bool freeze = false;
        bool Valid() const noexcept;
        bool operator==(const WorldIrradianceSettings &) const = default;
    };
    struct WorldProbeRecord { uint32_t updated = 0, slot = UINT32_MAX, previous = 0, padding = 0; };
    static_assert(sizeof(WorldProbeRecord) == 16);

    class WorldIrradianceCache final
    {
    public:
        static constexpr uint32_t Columns = 128, Rows = 96, Count = Columns * Rows;
        static constexpr uint32_t CountX = 32, CountY = 12, CountZ = 32;
        static constexpr uint32_t IrradianceTile = 8, DistanceTile = 16, MaximumUpdates = 512;
        static constexpr uint64_t AtlasBytes = uint64_t{Count} * (8*8 + 16*16) * 8 * 2;
        static constexpr uint64_t ScratchBytes = uint64_t{128} * MaximumUpdates * 8;
        static std::array<uint32_t, 3> Coordinates(uint32_t index) noexcept;
        static std::array<uint32_t, 2> BorderSource(uint32_t x, uint32_t y, uint32_t tile) noexcept;
        static float Visibility(float distance, float mean, float second) noexcept;
        void BeginFrame(GiSceneRevision revision, const WorldIrradianceSettings &settings);
        void Recorded() noexcept { recorded_ = true; }
        void Commit(bool accepted) noexcept;
        uint32_t ReadIndex() const noexcept { return read_; }
        uint32_t WriteIndex() const noexcept { return 1-read_; }
        uint32_t Frame() const noexcept { return frame_; }
        uint32_t Start() const noexcept { return cursor_; }
        uint32_t Updates() const noexcept { return settings_.freeze ? 0 : settings_.updates; }
        uint32_t Initialized() const noexcept { return initialized_; }
        uint32_t OldestAge() const noexcept;
        uint64_t Resets() const noexcept { return resets_; }
        const WorldIrradianceSettings &Settings() const noexcept { return settings_; }
        const std::vector<WorldProbeRecord> &Records() const noexcept { return records_; }
    private:
        WorldIrradianceSettings settings_{};
        GiSceneRevision revision_{};
        std::vector<WorldProbeRecord> records_ = std::vector<WorldProbeRecord>(Count);
        uint32_t read_ = 0, cursor_ = 0, frame_ = 1, initialized_ = 0;
        uint64_t resets_ = 0;
        bool recorded_ = false;
    };
}
