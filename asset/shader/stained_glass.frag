#version 450
// kp: webgl2

#if defined(KP_GRAPHICS_API_WEBGL2) && KP_GRAPHICS_API_WEBGL2
#define KP_SAMPLER(slot)
#define KP_BLOCK(slot) layout(std140)
#define KP_VARYING(slot)
#define opaque_depth kp_texture_0_4
#define MaterialData kp_block_0_3
#define pane frag_texcoord
#else
#define KP_SAMPLER(slot) layout(binding = slot)
#define KP_BLOCK(slot) layout(std140, binding = slot)
#define KP_VARYING(slot) layout(location = slot)
#endif

KP_BLOCK(3) uniform MaterialData { vec4 base_color; } material_data;
KP_SAMPLER(4) uniform sampler2D opaque_depth;
KP_VARYING(0) in vec2 pane;
layout(location = 0) out vec4 out_color;

float grain(vec2 cell)
{
    vec3 p = fract(cell.xyx * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
#if defined(KP_GRAPHICS_API_VULKAN) && KP_GRAPHICS_API_VULKAN
    pixel.y = textureSize(opaque_depth, 0).y - 1 - pixel.y;
#endif
    if (gl_FragCoord.z >= texelFetch(opaque_depth, pixel, 0).r) discard;

    // Vary optical thickness in pane space so the ripples stay fixed as the eye moves.
    vec2 q = mat2(0.8, -0.6, 0.6, 0.8) * pane;
    q += 0.008 * sin(q.yx * 43.0 + 1.8 * sin(q * 17.0));
    vec2 tile = q * vec2(11.0, 15.0);
    float detail = 1.0 - smoothstep(0.28, 0.95, length(fwidth(tile)));
    float facet = grain(floor(tile)) - 0.5;
    float ripple = sin(98.0 * q.x + 2.5 * sin(q.y * 52.0)) * sin(71.0 * q.y);
    vec4 tint = clamp(material_data.base_color, 0.0, 1.0);
    float density = tint.a * (1.45 + detail * (0.95 * facet + 0.28 * ripple));
    vec3 filter_color = pow(max(tint.rgb, vec3(0.001)), vec3(density));
    float glint = smoothstep(0.67, 1.0, ripple) * detail;
    // SRC_ALPHA + SRC_COLOR blending gives T * (background + surface light).
    out_color = vec4(filter_color, tint.a * (0.065 + 0.50 * glint));
}
