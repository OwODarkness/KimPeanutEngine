#ifndef KPENGINE_RUNTIME_GAMEPLAY_COMPONENT_PARTICLE_EMITTER_COMPONENT_H
#define KPENGINE_RUNTIME_GAMEPLAY_COMPONENT_PARTICLE_EMITTER_COMPONENT_H

#include <optional>

#include "gameplay/component/particle_simulation.h"
#include "gameplay/component/scene_component.h"
#include "render/particle_source.h"

namespace kpengine::gameplay
{
    class ParticleEmitterComponent final : public SceneComponent
    {
    public:
        explicit ParticleEmitterComponent(const ParticleEmitterActorDesc &desc);
        static constexpr uint32_t kMaxHoldTick = 3600;
        bool RestartAndHold(uint32_t tick);
        void Restart();
        void Stop();

        uint64_t GetTick() const { return simulation_.GetTick(); }
        size_t GetLiveCount() const { return simulation_.GetParticles().size(); }
        uint64_t GetSequence() const { return sequence_; }
        uint64_t GetDroppedCount() const { return simulation_.GetDroppedCount(); }
        bool IsHeld() const { return hold_tick_ && GetTick() >= *hold_tick_; }
        bool HasSource() const { return source_handle_.IsValid(); }

    protected:
        void OnActivate() override;
        void OnDeactivate() override;
        void OnTick(float delta_time) override;

    private:
        void Publish();

        ParticleSimulation simulation_;
        render::ParticleSourceHandle source_handle_;
        uint64_t sequence_ = 0;
        std::optional<uint32_t> hold_tick_;
    };
}

#endif
