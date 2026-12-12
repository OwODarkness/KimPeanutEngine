#version 450

layout(binding = 2) uniform sampler2D opaque_depth;
layout(location = 0) in vec2 sprite;
layout(location = 1) flat in vec4 tint;
layout(location = 2) flat in float flame;
layout(location = 0) out vec4 out_color;

// A shell seen edge-on has a longer optical path than one viewed head-on.
vec3 candle(float age)
{
    float rise = smoothstep(0.0, 0.28, age);
    float width = mix(0.265, 0.51, rise) * (1.0 - 0.96 * smoothstep(0.24, 1.05, age));
    float x = abs(sprite.x) / width;
    float x2 = x * x;
    float outer = sqrt(max(0.0, 1.0 - x2));
    float innerRadius = 0.93 * (1.0 - smoothstep(0.09, 0.39, age));
    float path = outer - sqrt(max(0.0, innerRadius * innerRadius - x2));
    float shell = outer - sqrt(max(0.0, 0.80 - x2));
    float ignition = smoothstep(0.125, 0.245, age + 0.038 * x);
    float fade = 1.0 - smoothstep(0.58, 1.02, age);
    vec3 blue = vec3(0.018, 0.23, 1.7) * shell;
    vec3 yellow = vec3(8.0, 3.5, 0.57) * path * path + vec3(3.8, 0.79, 0.018) * shell;
    float slice = exp2(-50.0 * sprite.y * sprite.y);
    float halo = pow(max(0.0, 1.0 - dot(sprite, sprite)), 3.0);
    return fade * (slice * mix(blue, yellow, ignition)
                   + vec3(0.034, 0.008, 0.001) * halo * rise);
}

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
#if KP_GRAPHICS_API_VULKAN
    pixel.y = textureSize(opaque_depth, 0).y - 1 - pixel.y;
#endif
    if (gl_FragCoord.z >= texelFetch(opaque_depth, pixel, 0).r) discard;
    float falloff = max(0.0, 1.0 - dot(sprite, sprite));
    vec3 emission = flame > 0.5 ? candle(1.0 - tint.a) : vec3(tint.a * falloff * falloff);
    out_color = vec4(tint.rgb * emission, 0.0);
}
