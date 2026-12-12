#ifndef KPENGINE_RUNTIME_GAMEPLAY_COMPONENT_PARTICLE_SIMULATION_H
#define KPENGINE_RUNTIME_GAMEPLAY_COMPONENT_PARTICLE_SIMULATION_H

#include <span>
#include <vector>

#include "gameplay/factory/particle_emitter_actor_factory.h"

namespace kpengine::gameplay
{
    struct ParticleState
    {
        Vector3f position;
        Vector3f velocity;
        uint32_t age_ticks;
        uint64_t serial;
    };

    class ParticleSimulation
    {
    public:
        explicit ParticleSimulation(const ParticleEmitterActorDesc &desc);
        void Restart();
        void Stop() { emitting_ = false; }
        void Step(const Transform3f &pose);

        const ParticleEmitterActorDesc &GetDescription() const { return desc_; }
        std::span<const ParticleState> GetParticles() const { return particles_; }
        uint32_t GetLifetimeTicks() const { return lifetime_ticks_; }
        uint64_t GetTick() const { return tick_; }
        uint64_t GetDroppedCount() const { return dropped_; }

    private:
        ParticleEmitterActorDesc desc_;
        std::vector<ParticleState> particles_;
        uint32_t lifetime_ticks_ = 0;
        uint32_t remainder_ = 0;
        uint64_t tick_ = 0;
        uint64_t next_serial_ = 0;
        uint64_t dropped_ = 0;
        bool emitting_ = true;
    };
}

#endif
