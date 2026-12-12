#ifndef KPENGINE_RUNTIME_PARTICLE_SOURCE_REGISTRY_H
#define KPENGINE_RUNTIME_PARTICLE_SOURCE_REGISTRY_H

#include <mutex>

#include "render/particle_source.h"

namespace kpengine::render
{
    // A producer can tick many times between frames. Only the newest packet is needed.
    class ParticleSourceRegistry final : public IParticleSourceSink
    {
    public:
        ParticleSourceHandle EnqueueCreate() override;
        bool EnqueueUpdate(ParticleSourceHandle handle, std::shared_ptr<const ParticlePacket> packet) override;
        bool EnqueueDestroy(ParticleSourceHandle handle) override;
        std::vector<std::shared_ptr<const ParticlePacket>> Snapshot() const;
        void Clear();

    private:
        struct Slot
        {
            ParticleSourceHandle handle;
            std::shared_ptr<const ParticlePacket> packet;
        };

        mutable std::mutex mutex_;
        HandleSystem<ParticleSourceHandle> handles_;
        std::vector<Slot> slots_;
    };
}

#endif
