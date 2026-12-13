#version 450

layout(std140, binding = 0) uniform Camera { mat4 view; mat4 proj; } camera;
layout(std140, binding = 1) uniform ObjectData { mat4 model; } object_data;

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec2 in_texcoord;
layout(location = 0) out vec2 frag_texcoord;

void main()
{
    frag_texcoord = in_texcoord;
#if defined(KP_STAINED_GLASS) && KP_STAINED_GLASS
    frag_texcoord = in_position.xy;
#endif
    vec4 world = object_data.model * vec4(in_position, 1.0);
    gl_Position = camera.proj * camera.view * world;
#if KP_GRAPHICS_API_VULKAN
    // Scene HDR follows the fullscreen lighting triangle, opposite the G-buffer's Y.
    gl_Position.y = -gl_Position.y;
    gl_Position.z = 0.5 * (gl_Position.z + gl_Position.w);
#endif
}
