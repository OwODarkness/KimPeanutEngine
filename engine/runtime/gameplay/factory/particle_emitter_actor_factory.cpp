#include "gameplay/factory/particle_emitter_actor_factory.h"

#include "gameplay/component/particle_emitter_component.h"
#include "gameplay/world/gameplay_world.h"

namespace kpengine::gameplay
{
    ActorHandle CreateParticleEmitterActor(GameplayWorld &world, const ParticleEmitterActorDesc &desc)
    {
        if (!IsValidParticleEmitter(desc))
            return {};

        // Level rollback cannot see this Actor until the factory returns its handle.
        struct PendingEmitter
        {
            GameplayWorld &world;
            ActorHandle handle;
            ~PendingEmitter()
            {
                if (handle.IsValid())
                    (void)world.DestroyActor(handle);
            }
        };
        const ActorHandle handle = world.CreateActor();
        PendingEmitter pending{world, handle};
        Actor *const actor = world.FindActor(handle);
        ParticleEmitterComponent *const emitter =
            actor ? actor->AddComponent<ParticleEmitterComponent>(desc) : nullptr;
        if (!emitter || !actor->SetRootComponent(emitter) ||
            !world.InitializeActor(handle) || !world.ActivateActor(handle) ||
            (actor->GetParticleSourceSink() && !emitter->HasSource()))
            return {};
        pending.handle = {};
        return handle;
    }
}
