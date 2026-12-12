#version 450

layout(binding = 2) uniform sampler2D base_color_texture;
layout(std140, binding = 3) uniform MaterialData { vec4 base_color; } material_data;
layout(binding = 4) uniform sampler2D opaque_depth;

layout(location = 0) in vec2 frag_texcoord;
layout(location = 0) out vec4 out_color;

void main()
{
    vec4 color = material_data.base_color * texture(base_color_texture, frag_texcoord);
    ivec2 pixel = ivec2(gl_FragCoord.xy);
#if KP_GRAPHICS_API_VULKAN
    pixel.y = textureSize(opaque_depth, 0).y - 1 - pixel.y;
#endif
    if (gl_FragCoord.z >= texelFetch(opaque_depth, pixel, 0).r) discard;
    out_color = vec4(color.rgb, clamp(color.a, 0.0, 1.0));
}
