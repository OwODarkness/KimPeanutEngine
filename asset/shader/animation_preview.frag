#version 450

layout(binding = 3) uniform sampler2D albedo;
layout(location = 0) in vec3 frag_normal;
layout(location = 1) in vec2 frag_uv;
layout(location = 2) in vec4 frag_color;
layout(location = 3) in float frag_weight;
layout(location = 0) out vec4 out_color;

void main()
{
    vec4 color = texture(albedo, frag_uv) * frag_color;
    if (color.a < 0.5) discard;
    vec3 n = normalize(frag_normal);
    float key = max(dot(n, normalize(vec3(-0.7, 1.0, 0.75))), 0.0);
    float fill = max(dot(n, normalize(vec3(0.9, 0.3, -0.7))), 0.0);
    vec3 light = vec3(0.38 + 0.08 * n.y) + vec3(0.80, 0.76, 0.68) * key
               + vec3(0.31, 0.42, 0.54) * fill;
    if (frag_weight >= 0.0)
    {
        vec3 cold = vec3(0.03, 0.06, 0.21);
        vec3 mid = vec3(0.03, 0.82, 0.80);
        vec3 hot = vec3(1.0, 0.33, 0.04);
        vec3 heat = mix(cold, mid, clamp(frag_weight * 2.0, 0.0, 1.0));
        out_color = vec4(mix(heat, hot, max(0.0, frag_weight * 2.0 - 1.0)), 1.0);
    }
    else
    {
        out_color = vec4(color.rgb * light, 1.0);
    }
}
