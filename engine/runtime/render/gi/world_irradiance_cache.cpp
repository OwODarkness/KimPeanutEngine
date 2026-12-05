#include "world_irradiance_cache.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace kpengine::render
{
    bool WorldIrradianceSettings::Valid() const noexcept
    {
        return std::isfinite(origin.x_) && std::isfinite(origin.y_) && std::isfinite(origin.z_) &&
            std::isfinite(spacing) && spacing >= .05f && spacing <= 10 &&
            std::isfinite(distance) && distance >= spacing && distance <= 1000 &&
            std::isfinite(hysteresis) && hysteresis >= 0 && hysteresis <= .95f &&
            std::isfinite(normal_bias) && normal_bias >= 0 && normal_bias <= spacing &&
            std::isfinite(view_bias) && view_bias >= 0 && view_bias <= spacing &&
            updates && updates <= 512 && rays >= 32 && rays <= 128 && max_age >= 24 && max_age <= 4096;
    }
    std::array<uint32_t, 3> WorldIrradianceCache::Coordinates(uint32_t i) noexcept
    { return {i % CountX, (i / CountX) % CountY, i / (CountX*CountY)}; }
    std::array<uint32_t, 2> WorldIrradianceCache::BorderSource(uint32_t x, uint32_t y, uint32_t tile) noexcept
    {
        const bool edge_x = x == 0 || x == tile-1, edge_y = y == 0 || y == tile-1;
        if (edge_x && edge_y) return {x == 0 ? tile-2 : 1, y == 0 ? tile-2 : 1};
        if (edge_x) return {x == 0 ? 1 : tile-2, tile-1-y};
        if (edge_y) return {tile-1-x, y == 0 ? 1 : tile-2};
        return {x, y};
    }
    float WorldIrradianceCache::Visibility(float r, float mean, float second) noexcept
    {
        const float variance = std::max(0.f, second-mean*mean);
        const float delta = std::max(0.f, r-mean);
        if (delta == 0) return 1;
        const float weight = variance / (variance + delta*delta + 1e-6f);
        return weight*weight*weight;
    }
    void WorldIrradianceCache::BeginFrame(GiSceneRevision revision, const WorldIrradianceSettings &settings)
    {
        if (!settings.Valid()) throw std::invalid_argument("Invalid world irradiance budget or volume");
        recorded_ = false;
        const bool layout_changed=settings_.origin!=settings.origin||settings_.spacing!=settings.spacing||
            settings_.distance!=settings.distance||settings_.rays!=settings.rays||frame_==UINT32_MAX;
        if (revision_ != revision || layout_changed)
        {
            for (auto &record : records_) record = {};
            initialized_ = 0;
            if(layout_changed){cursor_=0;frame_=1;}
            ++resets_;
        }
        revision_ = revision; settings_ = settings;
        for (auto &record : records_) { record.previous = record.updated; record.slot = UINT32_MAX; }
        for (uint32_t i = 0; i < Updates(); ++i)
            records_[(cursor_+i)%Count].slot = i;
    }
    void WorldIrradianceCache::Commit(bool accepted) noexcept
    {
        if (accepted && recorded_)
        {
            for (uint32_t i = 0; i < Updates(); ++i)
            {
                auto &record = records_[(cursor_+i)%Count];
                if (!record.updated) ++initialized_;
                record.updated = frame_;
            }
            cursor_ = (cursor_+Updates())%Count; read_ = 1-read_; ++frame_;
        }
        recorded_ = false;
    }
    uint32_t WorldIrradianceCache::OldestAge() const noexcept
    {
        uint32_t oldest=0;
        for(const auto &record:records_)if(record.updated)oldest=std::max(oldest,frame_-record.updated);
        return oldest;
    }
}
