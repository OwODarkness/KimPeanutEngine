#ifndef KPENGINE_RUNTIME_GAMEPLAY_FACTORY_PARTICLE_EMITTER_ACTOR_FACTORY_H
#define KPENGINE_RUNTIME_GAMEPLAY_FACTORY_PARTICLE_EMITTER_ACTOR_FACTORY_H

#include <cstdint>

#include "gameplay/actor/actor_types.h"
#include "math/math_header.h"

namespace kpengine::gameplay
{
    class GameplayWorld;

    struct ParticleEmitterActorDesc
    {
        Transform3f transform{};
        uint32_t seed = 17;
        uint32_t capacity = 256;
        uint32_t rate_per_second = 120;
        uint32_t burst = 16;
        float lifetime_seconds = 2.f;
        Vector3f velocity{0.f, 4.f, 0.f};
        Vector3f velocity_spread{0.8f, 0.5f, 0.8f};
        Vector3f gravity{0.f, -4.f, 0.f};
        float half_size = 0.035f;
        Vector3f linear_rgb{4.f, 1.2f, 0.2f};
        bool candle_flame = false;
    };

    bool IsValidParticleEmitter(const ParticleEmitterActorDesc &desc);
    ActorHandle CreateParticleEmitterActor(GameplayWorld &world, const ParticleEmitterActorDesc &desc);
}

#endif
