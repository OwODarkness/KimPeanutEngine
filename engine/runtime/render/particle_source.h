#ifndef KPENGINE_RUNTIME_PARTICLE_SOURCE_H
#define KPENGINE_RUNTIME_PARTICLE_SOURCE_H

#include <cstdint>
#include <memory>
#include <vector>

#include "base/handle.h"
#include "spatial/aabb.h"

namespace kpengine::render
{
    inline constexpr uint32_t kMaxParticleInstances = 131072;
    using ParticleSourceHandle = Handle<struct ParticleSourceTag>;

    struct ParticleSample
    {
        Vector3f center{};
        float half_size = 0;
        Vector3f linear_rgb{};
        float opacity = 0;
    };

    struct ParticlePacket
    {
        uint64_t sequence = 0;
        uint64_t tick = 0;
        spatial::AABB world_bounds{};
        bool candle_flame = false;
        std::vector<ParticleSample> samples;
    };

    class IParticleSourceSink
    {
    public:
        virtual ~IParticleSourceSink() = default;
        virtual ParticleSourceHandle EnqueueCreate() = 0;
        virtual bool EnqueueUpdate(ParticleSourceHandle handle, std::shared_ptr<const ParticlePacket> packet) = 0;
        virtual bool EnqueueDestroy(ParticleSourceHandle handle) = 0;
    };
}

#endif
