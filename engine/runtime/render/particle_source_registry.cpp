#include "particle_source_registry.h"

namespace kpengine::render
{
    ParticleSourceHandle ParticleSourceRegistry::EnqueueCreate()
    {
        std::scoped_lock lock(mutex_);
        const auto handle = handles_.Create();
        if (handle.id >= slots_.size()) slots_.resize(handle.id + 1);
        slots_[handle.id].handle = handle;
        return handle;
    }

    bool ParticleSourceRegistry::EnqueueUpdate(ParticleSourceHandle handle,
                                               std::shared_ptr<const ParticlePacket> packet)
    {
        if (!packet || packet->samples.size() > kMaxParticleInstances) return false;
        std::scoped_lock lock(mutex_);
        if (handle.id >= slots_.size() || slots_[handle.id].handle != handle) return false;
        // Release the previous packet after unlocking, even when this was its last owner.
        slots_[handle.id].packet.swap(packet);
        return true;
    }

    bool ParticleSourceRegistry::EnqueueDestroy(ParticleSourceHandle handle)
    {
        std::scoped_lock lock(mutex_);
        if (handle.id >= slots_.size() || slots_[handle.id].handle != handle) return false;
        handles_.Destroy(handle);
        slots_[handle.id] = {};
        while (!slots_.empty() && !slots_.back().handle.IsValid())
            slots_.pop_back();
        return true;
    }

    std::vector<std::shared_ptr<const ParticlePacket>> ParticleSourceRegistry::Snapshot() const
    {
        std::scoped_lock lock(mutex_);
        std::vector<std::shared_ptr<const ParticlePacket>> packets;
        packets.reserve(slots_.size());
        for (const auto &slot : slots_)
            if (slot.packet) packets.push_back(slot.packet);
        return packets;
    }

    void ParticleSourceRegistry::Clear()
    {
        std::scoped_lock lock(mutex_);
        for (auto &slot : slots_)
        {
            if (slot.handle.IsValid()) handles_.Destroy(slot.handle);
        }
        slots_.clear();
    }
}
