#include "temporal_irradiance.h"
#include <array>
#include <bit>
#include "render/light/light_gpu_data.h"
#include "render/render_scene_coordinator.h"

namespace kpengine::render
{
    GiSceneRevision BuildGiSceneRevision(const RenderSceneFrameInput &input, uint64_t material_revision)
    {
        const auto combine = [](uint64_t &hash, uint64_t value) { hash = (hash ^ value) * 1099511628211ull; };
        uint64_t lights = input.light_revision;
        if (!lights)
        {
            // Synthetic frame consumers may not have a LightWorld revision.
            lights = 1469598103934665603ull;
            for (const auto &light : input.lights)
            {
                combine(lights, light.handle.id); combine(lights, light.handle.generation);
                const auto record = EncodeLightGpuData(light.desc);
                if (record)
                    for (const auto word : std::bit_cast<std::array<uint32_t, sizeof(LightGpuData) / 4>>(*record)) combine(lights, word);
            }
        }
        uint64_t environment = 1469598103934665603ull;
        if (input.environment)
        {
            combine(environment, input.environment->texture_asset.Pack());
            combine(environment, std::bit_cast<uint32_t>(input.environment->ibl_intensity));
        }
        if (input.environment_handle)
        {
            combine(environment, input.environment_handle->id);
            combine(environment, input.environment_handle->generation);
        }
        return {input.render_world.GetStructuralRevision(), material_revision, lights, environment,
            input.render_world.GetRevision()};
    }
}
