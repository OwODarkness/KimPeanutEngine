#version 450

layout(binding = 0) uniform sampler2D lighting_beauty;
layout(binding = 1) uniform sampler2D lighting_diffuse_fallback;
layout(binding = 2) uniform sampler2D diffuse_irradiance;
layout(binding = 3) uniform sampler2D gbuffer_albedo;
layout(binding = 4) uniform sampler2D gbuffer_material;
layout(std140, binding = 5) uniform GiConstants { vec4 irradiance; vec4 mode; } gi;
layout(location = 0) in vec2 frag_texcoord;
layout(location = 0) out vec4 out_color;

void main()
{
    if (gi.mode.x > 0.5)
    {
        out_color = vec4(max(gi.irradiance.rgb, vec3(0.0)), clamp(gi.irradiance.a, 0.0, 1.0));
        return;
    }
    vec2 lighting_uv = frag_texcoord;
#if KP_GRAPHICS_API_VULKAN
    // Preserve the existing SceneHdr orientation across the added fullscreen pass.
    lighting_uv.y = 1.0 - lighting_uv.y;
#endif
    vec4 beauty = texture(lighting_beauty, lighting_uv);
    if (gi.mode.y > 0.5) { out_color = beauty; return; }
    vec4 fallback = texture(lighting_diffuse_fallback, lighting_uv);
    vec4 estimate = texture(diffuse_irradiance, lighting_uv);
    float confidence = clamp(estimate.a, 0.0, 1.0) * fallback.a;
    if (confidence == 0.0) { out_color = beauty; return; }
    vec3 albedo = max(texture(gbuffer_albedo, frag_texcoord).rgb, vec3(0.0));
    float metallic = clamp(texture(gbuffer_material, frag_texcoord).r, 0.0, 1.0);
    vec3 f0 = mix(vec3(0.04), albedo, metallic);
    vec3 rho = (vec3(1.0) - f0) * (1.0 - metallic) * albedo;
    out_color = vec4(beauty.rgb + confidence * (rho * max(estimate.rgb, vec3(0.0)) / 3.14159265358979323846 - fallback.rgb), beauty.a);
}
