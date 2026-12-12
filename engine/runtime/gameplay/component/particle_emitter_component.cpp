#include "gameplay/component/particle_emitter_component.h"

#include <cmath>
#include <numbers>

#include "gameplay/actor/actor.h"
#include "gameplay/gameplay_clock.h"

namespace kpengine::gameplay
{
    namespace
    {
        struct FlameMotion
        {
            Vector3f lean{};
            Vector3f curl{};
            float width = 1.f;
            float brightness = 1.f;
        };

        FlameMotion SampleFlame(uint32_t seed, uint64_t tick)
        {
            // Independent phases and time scales keep neighboring wicks out of lockstep.
            const uint32_t key = seed * 2654435761u;
            const float phase = static_cast<float>(key >> 16) * (2.f * std::numbers::pi_v<float> / 65536.f);
            const float tempo = 0.72f + static_cast<float>(key & 0xffffu) * (0.67f / 65536.f);
            const float cycles = static_cast<float>(tick) * (tempo / kFixedTickRate);
            const float radians = 2.f * std::numbers::pi_v<float> * cycles;
            const float draft = std::sin(0.26f * radians + phase);
            const float sway = std::sin(0.64f * radians + 2.7f * phase + 0.5f * draft);
            const float pulse = std::sin(1.02f * radians + phase + 0.55f * sway);
            const float lift = 0.18f * sway + 0.07f * pulse;
            return {{0.43f * draft + 0.16f * sway, lift, 0.26f * sway - 0.09f * pulse},
                    {0.08f * pulse, 0.f, 0.11f * draft},
                    0.90f - 0.05f * sway + 0.02f * pulse,
                    1.f + 0.055f * draft + 0.032f * pulse};
        }
    }

    ParticleEmitterComponent::ParticleEmitterComponent(const ParticleEmitterActorDesc &desc)
        : simulation_(desc)
    {
        SetLocalTransform(desc.transform);
    }

    void ParticleEmitterComponent::OnActivate()
    {
        SceneComponent::OnActivate();
        if (auto *sink = GetOwner()->GetParticleSourceSink())
            source_handle_ = sink->EnqueueCreate();
        Restart();
    }

    void ParticleEmitterComponent::OnDeactivate()
    {
        if (HasSource())
            (void)GetOwner()->GetParticleSourceSink()->EnqueueDestroy(source_handle_);
        source_handle_ = {};
        simulation_.Restart();
        hold_tick_.reset();
        SceneComponent::OnDeactivate();
    }

    void ParticleEmitterComponent::Restart()
    {
        ++sequence_;
        hold_tick_.reset();
        simulation_.Restart();
        Publish();
    }

    bool ParticleEmitterComponent::RestartAndHold(uint32_t tick)
    {
        if (tick > kMaxHoldTick)
            return false;
        Restart();
        hold_tick_ = tick;
        return true;
    }

    void ParticleEmitterComponent::Stop()
    {
        hold_tick_.reset();
        simulation_.Stop();
    }

    void ParticleEmitterComponent::OnTick(float delta_time)
    {
        SceneComponent::OnTick(delta_time);
        if (IsHeld())
            return;
        const bool was_live = GetLiveCount() != 0;
        simulation_.Step(GetWorldTransform());
        if (was_live || GetLiveCount() || IsHeld())
            Publish();
    }

    void ParticleEmitterComponent::Publish()
    {
        if (!HasSource())
            return;

        const auto &desc = simulation_.GetDescription();
        auto packet = std::make_shared<render::ParticlePacket>();
        packet->sequence = sequence_;
        packet->tick = GetTick();
        packet->candle_flame = desc.candle_flame;
        packet->samples.reserve(GetLiveCount());

        const auto motion = desc.candle_flame ? SampleFlame(desc.seed, GetTick()) : FlameMotion{};
        const auto color = desc.linear_rgb * motion.brightness;
        for (const ParticleState &particle : simulation_.GetParticles())
        {
            const float age = static_cast<float>(particle.age_ticks) / simulation_.GetLifetimeTicks();
            Vector3f center = particle.position;
            if (desc.candle_flame)
            {
                // Anchor the base and let the tip lag the bend in the body.
                const float curve = 4.f * age * (1.f - age);
                center += (motion.lean * (age * age) + motion.curl * curve) * desc.half_size;
            }
            if (packet->samples.empty())
                packet->world_bounds = {center, center};
            else
                packet->world_bounds.ExpandToInclude(center);
            packet->samples.push_back({center, desc.half_size * motion.width, color, 1.f - age});
        }
        if (!packet->samples.empty())
        {
            const float radius = desc.half_size * std::numbers::sqrt2_v<float>;
            packet->world_bounds.min_ -= radius;
            packet->world_bounds.max_ += radius;
        }
        (void)GetOwner()->GetParticleSourceSink()->EnqueueUpdate(source_handle_, std::move(packet));
    }
}
