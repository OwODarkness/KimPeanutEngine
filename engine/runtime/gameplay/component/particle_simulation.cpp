#include "gameplay/component/particle_simulation.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "gameplay/gameplay_clock.h"

namespace kpengine::gameplay
{
    namespace
    {
        bool Finite(const Vector3f &v)
        {
            return std::isfinite(v.x_) && std::isfinite(v.y_) && std::isfinite(v.z_);
        }

        bool Nonnegative(const Vector3f &v)
        {
            return Finite(v) && v.x_ >= 0.f && v.y_ >= 0.f && v.z_ >= 0.f;
        }

        double LifetimeTicks(float seconds)
        {
            return std::round(static_cast<double>(seconds) * kFixedTickRate);
        }

        bool HasFiniteEnvelope(const ParticleEmitterActorDesc &desc)
        {
            // Bound full overlap in RGBA16F. Peak candle emission (<12) times flicker (1.22) stays below 15.
            const auto &rgb = desc.linear_rgb;
            const double peak = std::max({rgb.x_, rgb.y_, rgb.z_}) * (desc.candle_flame ? 15.0 : 1.0);
            if (peak * desc.capacity > 65504.0)
                return false;

            // Bound all rotated velocities, displacement and billboard expansion before allocation.
            const auto magnitude = [](const Vector3f &v) {
                return std::abs(double(v.x_)) + std::abs(double(v.y_)) + std::abs(double(v.z_));
            };
            const double duration = std::max(1.0, LifetimeTicks(desc.lifetime_seconds) / kFixedTickRate);
            const double speed = magnitude(desc.velocity) + magnitude(desc.velocity_spread) +
                                 duration * magnitude(desc.gravity);
            const double extent = magnitude(desc.transform.position_) + duration * speed + 3.0 * desc.half_size;
            return extent < std::numeric_limits<float>::max() / 4.0;
        }

        // SplitMix64 on the request index. Dropped births still own their indices.
        float Variation(uint32_t seed, uint64_t serial, uint32_t axis)
        {
            uint64_t value = (uint64_t{seed} << 32) + 3 * serial + axis + 0x9e3779b97f4a7c15ULL;
            value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
            value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
            value ^= value >> 31;
            return static_cast<float>(value >> 40) * (1.f / 8388608.f) - 1.f;
        }
    }

    bool IsValidParticleEmitter(const ParticleEmitterActorDesc &desc)
    {
        const auto &rotation = desc.transform.rotator_;
        return desc.capacity > 0 && desc.capacity <= 4096 && desc.burst <= desc.capacity &&
               desc.rate_per_second <= 4096 && desc.lifetime_seconds > 0.f &&
               LifetimeTicks(desc.lifetime_seconds) <= std::numeric_limits<uint32_t>::max() &&
               std::isfinite(desc.half_size) && desc.half_size > 0.f &&
               Finite(desc.velocity) && Nonnegative(desc.velocity_spread) && Finite(desc.gravity) &&
               Nonnegative(desc.linear_rgb) && Finite(desc.transform.position_) &&
               Finite(desc.transform.scale_) && std::isfinite(rotation.pitch_) &&
               std::isfinite(rotation.yaw_) && std::isfinite(rotation.roll_) && HasFiniteEnvelope(desc);
    }

    ParticleSimulation::ParticleSimulation(const ParticleEmitterActorDesc &desc) : desc_(desc)
    {
        if (!IsValidParticleEmitter(desc_))
            throw std::invalid_argument("Invalid particle emitter description");

        lifetime_ticks_ = std::max(1u, static_cast<uint32_t>(LifetimeTicks(desc_.lifetime_seconds)));
        particles_.reserve(desc_.capacity);
    }

    void ParticleSimulation::Restart()
    {
        particles_.clear();
        remainder_ = 0;
        tick_ = next_serial_ = dropped_ = 0;
        emitting_ = true;
    }

    void ParticleSimulation::Step(const Transform3f &pose)
    {
        constexpr float dt = 1.f / kFixedTickRate;
        ++tick_;
        size_t live = 0;
        for (ParticleState &particle : particles_)
        {
            if (++particle.age_ticks >= lifetime_ticks_)
                continue;
            particle.velocity += desc_.gravity * dt;
            particle.position += particle.velocity * dt;
            if (&particles_[live] != &particle)
                particles_[live] = particle;
            ++live;
        }
        particles_.resize(live);
        if (!emitting_)
            return;

        remainder_ += desc_.rate_per_second;
        const uint32_t requests = remainder_ / kFixedTickRate + (tick_ == 1 ? desc_.burst : 0);
        remainder_ %= kFixedTickRate;
        const uint32_t admitted = std::min(requests, desc_.capacity - static_cast<uint32_t>(live));
        dropped_ += requests - admitted;
        const uint64_t first = next_serial_;
        next_serial_ += requests;
        if (!admitted)
            return;

        // DegreeToRadian multiplies by pi before dividing. Preserve ordinary angles exactly.
        const auto safe_degrees = [](float degrees) {
            return std::abs(degrees) > std::numeric_limits<float>::max() / 4.f
                       ? std::fmod(degrees, 360.f) : degrees;
        };
        const auto &rotation = pose.rotator_;
        const auto orientation = Rotatorf{safe_degrees(rotation.pitch_), safe_degrees(rotation.yaw_),
                                          safe_degrees(rotation.roll_)}.ToQuat();
        for (uint32_t i = 0; i < admitted; ++i)
        {
            const uint64_t serial = first + i;
            const Vector3f jitter{Variation(desc_.seed, serial, 0), Variation(desc_.seed, serial, 1),
                                  Variation(desc_.seed, serial, 2)};
            const Vector3f local = desc_.velocity + desc_.velocity_spread * jitter;
            particles_.push_back({pose.position_, orientation.RotateVector(local), 0, serial});
        }
    }
}
