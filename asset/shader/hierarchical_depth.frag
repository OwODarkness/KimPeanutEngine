#version 450
layout(binding = 0) uniform sampler2D source_depth;
layout(std140, binding = 1) uniform HierarchicalDepthConstants
{
    mat4 inverse_projection;
    vec4 mode;
} constants;
layout(location = 0) out vec2 out_interval;

bool valid_interval(vec2 value)
{
    return !any(isnan(value)) && !any(isinf(value)) && value.x >= 0.0 && value.y > 0.0 && value.x <= value.y;
}

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    ivec2 extent = textureSize(source_depth, 0);
    out_interval = vec2(1.0, 0.0);
    if (constants.mode.x > 0.5)
    {
        float depth = texelFetch(source_depth, pixel, 0).r;
        if (isnan(depth) || isinf(depth) || depth < 0.0 || depth >= 1.0) return;
        vec2 ndc = (vec2(pixel) + 0.5) / vec2(extent) * 2.0 - 1.0;
#if KP_GRAPHICS_API_VULKAN
        ndc.y = -ndc.y;
#endif
        vec4 position = constants.inverse_projection * vec4(ndc, depth * 2.0 - 1.0, 1.0);
        float linear_depth = -position.z / position.w;
        if (isnan(linear_depth) || isinf(linear_depth) || linear_depth <= 0.0) return;
        uint bits = floatBitsToUint(linear_depth);
        out_interval = vec2(uintBitsToFloat(bits - 1u), uintBitsToFloat(min(bits + 1u, 0x7f7fffffu)));
        return;
    }
    ivec2 parent = pixel;
#if !KP_GRAPHICS_API_VULKAN
    // Anchor odd footprints at the displayed top-left on both APIs.
    parent.y = (extent.y + 1) / 2 - 1 - pixel.y;
#endif
    for (int y = 0; y < 2; ++y) for (int x = 0; x < 2; ++x)
    {
        ivec2 child = parent * 2 + ivec2(x, y);
        if (any(greaterThanEqual(child, extent))) continue;
#if !KP_GRAPHICS_API_VULKAN
        child.y = extent.y - 1 - child.y;
#endif
        vec2 value = texelFetch(source_depth, child, 0).rg;
        if (!valid_interval(value)) continue;
        if (!valid_interval(out_interval)) out_interval = value;
        else out_interval = vec2(min(out_interval.x, value.x), max(out_interval.y, value.y));
    }
}
