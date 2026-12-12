#version 450

layout(std140, binding = 0) uniform Camera { mat4 view; mat4 proj; } camera;
struct Particle { vec4 center_size; vec4 color_opacity; };
layout(std430, binding = 1) readonly buffer Instances { Particle samples[]; };

layout(location = 0) in vec2 corner;
layout(location = 0) out vec2 sprite;
layout(location = 1) flat out vec4 tint;
layout(location = 2) flat out float flame;

void main()
{
#if KP_GRAPHICS_API_VULKAN
    Particle p = samples[gl_InstanceIndex];
#else
    Particle p = samples[gl_InstanceID];
#endif
    sprite = corner;
    tint = p.color_opacity;
    flame = p.center_size.w < 0.0 ? 1.0 : 0.0;
    vec4 center = camera.view * vec4(p.center_size.xyz, 1.0);
    center.xy += corner * abs(p.center_size.w);
    gl_Position = camera.proj * center;
#if KP_GRAPHICS_API_VULKAN
    gl_Position.y = -gl_Position.y;
    gl_Position.z = 0.5 * (gl_Position.z + gl_Position.w);
#endif
}
