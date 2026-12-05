#include "render/light/light_gpu_data.h"

#include <algorithm>
#include <bit>

namespace kpengine::render
{
    namespace
    {
        LightGpuShadowKind ToGpuShadowKind(ShadowKind kind)
        {
            switch (kind)
            {
            case ShadowKind::Directional2D:
                return LightGpuShadowKind::Directional2D;
            case ShadowKind::Spot2D:
                return LightGpuShadowKind::Spot2D;
            case ShadowKind::PointCube:
                return LightGpuShadowKind::PointCube;
            }
            return LightGpuShadowKind::Unshadowed;
        }
    }

    bool IsLightGpuFrameHeaderCompatible(const LightGpuFrameHeader &header)
    {
        return header.abi_version == kLightGpuDataAbiVersion &&
               header.light_count <= kMaxFrameLights &&
               header.light_stride == sizeof(LightGpuData);
    }

    std::optional<LightGpuData> EncodeLightGpuData(const LightDesc &light)
    {
        if (!IsLightDescValid(light))
        {
            return std::nullopt;
        }

        LightGpuData result{};
        result.color_intensity = Vector4f{light.color, light.intensity};
        result.layer_mask = light.layer_mask;
        result.enabled = light.enabled ? 1U : 0U;

        switch (light.type)
        {
        case LightType::Directional:
        {
            const auto &directional = std::get<DirectionalLightData>(light.type_data);
            result.direction_inner_cone =
                Vector4f{directional.direction.GetSafetyNormalize(), 0.0f};
            result.type = static_cast<uint32_t>(LightGpuType::Directional);
            break;
        }
        case LightType::Point:
        {
            const auto &point = std::get<PointLightData>(light.type_data);
            result.position_range = Vector4f{point.position, point.range};
            if (point.half_axis_u.SquareLength() > 0.f)
            {
                const auto normal = point.half_axis_u.CrossProduct(point.half_axis_v).GetSafetyNormalize();
                result.direction_inner_cone = Vector4f{normal, 1.f};
                result.outer_cone_radians = light.shadow.has_value() ? 1.f : 0.f;
                // Rectangle axes occupy the existing 24-byte reserved tail; stride stays 96.
                result.reserved = std::bit_cast<std::array<uint32_t, 6>>(std::array{
                    point.half_axis_u.x_, point.half_axis_u.y_, point.half_axis_u.z_,
                    point.half_axis_v.x_, point.half_axis_v.y_, point.half_axis_v.z_});
            }
            result.type = static_cast<uint32_t>(LightGpuType::Point);
            break;
        }
        case LightType::Spot:
        {
            const auto &spot = std::get<SpotLightData>(light.type_data);
            result.position_range = Vector4f{spot.position, spot.range};
            result.direction_inner_cone =
                Vector4f{spot.direction.GetSafetyNormalize(), spot.inner_cone_radians};
            result.outer_cone_radians = spot.outer_cone_radians;
            result.type = static_cast<uint32_t>(LightGpuType::Spot);
            break;
        }
        }
        return result;
    }

    namespace
    {
        void ResolveGpuShadow(LightGpuData &gpu_light, const Light &light,
                              const ResolvedLightShadowBindings &resolved_shadows)
        {
            const auto resolved_shadow = std::find_if(
                resolved_shadows.begin(), resolved_shadows.end(),
                [&light](const ResolvedLightShadowBinding &binding)
                {
                    const bool valid_slot =
                        (binding.kind == ShadowKind::Directional2D && binding.binding_slot == 0) ||
                        (binding.kind == ShadowKind::Spot2D && binding.binding_slot == 1) ||
                        (binding.kind == ShadowKind::PointCube && binding.binding_slot == 2);
                    return light.handle == binding.source_light &&
                           light.desc.shadow.has_value() &&
                           *light.desc.shadow == binding.shadow &&
                           IsShadowKindCompatible(light.desc.type, binding.kind) &&
                           valid_slot;
                });
            if (resolved_shadow != resolved_shadows.end())
            {
                gpu_light.shadow_kind =
                    static_cast<uint32_t>(ToGpuShadowKind(resolved_shadow->kind));
                gpu_light.shadow_binding_slot = resolved_shadow->binding_slot;
            }
        }
    }

    std::vector<LightGpuData> BuildLightGpuRecords(
        std::span<const Light> lights, const ResolvedLightShadowBindings &resolved_shadows,
        size_t capacity)
    {
        std::vector<LightGpuData> records;
        records.reserve(std::min(lights.size(), capacity));
        for (const Light &light : lights)
        {
            if (records.size() == capacity) break;
            auto encoded = EncodeLightGpuData(light.desc);
            if (!encoded) continue;
            ResolveGpuShadow(*encoded, light, resolved_shadows);
            records.push_back(*encoded);
        }
        return records;
    }

    LightGpuFrameData BuildLightGpuFrameData(
        std::span<const Light> lights,
        const ResolvedLightShadowBindings &resolved_shadows)
    {
        LightGpuFrameData result{};
        const size_t count = std::min(lights.size(), static_cast<size_t>(kMaxFrameLights));
        for (size_t index = 0; index < count; ++index)
        {
            const std::optional<LightGpuData> encoded = EncodeLightGpuData(lights[index].desc);
            if (encoded.has_value())
            {
                LightGpuData &gpu_light = result.lights[index];
                gpu_light = *encoded;
                ResolveGpuShadow(gpu_light, lights[index], resolved_shadows);
                ++result.header.light_count;
            }
        }
        return result;
    }

    LightGpuFrameData BuildLightGpuFrameData(
        std::span<const Light> lights,
        const std::optional<ResolvedLightShadowBinding> &resolved_shadow)
    {
        ResolvedLightShadowBindings bindings;
        if (resolved_shadow.has_value())
        {
            bindings.push_back(*resolved_shadow);
        }
        return BuildLightGpuFrameData(lights, bindings);
    }
}
