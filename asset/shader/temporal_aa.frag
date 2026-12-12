#version 460

#if KP_RAY_QUERY
#extension GL_EXT_ray_query : require
layout(binding = 8) uniform accelerationStructureEXT scene_tlas;
#endif

layout(binding = 0) uniform sampler2D current_hdr;
layout(binding = 1) uniform sampler2D motion_depth_validity;
layout(binding = 2) uniform sampler2D current_normal;
layout(binding = 3) uniform sampler2D previous_history;
layout(binding = 4) uniform sampler2D previous_metadata;
layout(binding = 5) uniform sampler2D current_identity;
layout(binding = 6) uniform sampler2D previous_identity;
layout(binding = 7, std140) uniform TemporalAaOptions
{
    vec4 values;
    vec4 stationary;
    mat4 inverse_view_projection;
    mat4 view;
} options;

layout(location = 0) in vec2 frag_texcoord;
layout(location = 0) out vec4 out_resolved;
layout(location = 1) out vec4 out_metadata;
layout(location = 2) out vec4 out_identity;

vec2 SignNotZero(vec2 value)
{
    return vec2(value.x >= 0.0 ? 1.0 : -1.0,
                value.y >= 0.0 ? 1.0 : -1.0);
}

vec2 EncodeOctahedralNormal(vec3 normal)
{
    normal /= abs(normal.x) + abs(normal.y) + abs(normal.z);
    vec2 encoded = normal.xy;
    if (normal.z < 0.0)
        encoded = (1.0 - abs(encoded.yx)) * SignNotZero(encoded.xy);
    return encoded * 0.5 + 0.5;
}

vec3 DecodeOctahedralNormal(vec2 encoded)
{
    const vec2 f = encoded * 2.0 - 1.0;
    vec3 normal = vec3(f, 1.0 - abs(f.x) - abs(f.y));
    if (normal.z < 0.0)
        normal.xy = (1.0 - abs(normal.yx)) * SignNotZero(normal.xy);
    return normalize(normal);
}

vec4 EncodeHistoryMetadata(vec3 normal, float view_depth)
{
    const float max_depth = 65504.0;
    const float log_range = log2(1.0 + max_depth);
    const float normalized_depth = log2(1.0 + clamp(view_depth, 0.0, max_depth)) /
                                   log_range;
    const uint packed_depth = uint(round(normalized_depth * 65535.0));
    return vec4(EncodeOctahedralNormal(normal),
                float((packed_depth >> 8u) & 255u) / 255.0,
                float(packed_depth & 255u) / 255.0);
}

vec3 DecodeHistoryNormal(vec4 metadata)
{
    return DecodeOctahedralNormal(metadata.xy);
}

float DecodeHistoryDepth(vec4 metadata)
{
    const uint high_byte = uint(round(metadata.z * 255.0));
    const uint low_byte = uint(round(metadata.w * 255.0));
    const uint packed_depth = (high_byte << 8u) | low_byte;
    const float normalized_depth = float(packed_depth) / 65535.0;
    return exp2(normalized_depth * log2(1.0 + 65504.0)) - 1.0;
}

vec3 SampleCatmullRom(sampler2D source, vec2 uv)
{
    const vec2 extent = vec2(textureSize(source, 0));
    const vec2 position = uv * extent - 0.5;
    const vec2 base = floor(position);
    const vec2 f = position - base;
    const vec2 f2 = f * f;
    const vec2 f3 = f2 * f;
    const vec2 w0 = -0.5 * f + f2 - 0.5 * f3;
    const vec2 w1 = 1.0 - 2.5 * f2 + 1.5 * f3;
    const vec2 w2 = 0.5 * f + 2.0 * f2 - 1.5 * f3;
    const vec2 w3 = -0.5 * f2 + 0.5 * f3;
    const vec2 weights[3] = vec2[3](w0, w1 + w2, w3);
    const vec2 positions[3] = vec2[3](base - 0.5,
        base + 0.5 + w2 / (w1 + w2), base + 2.5);
    vec3 value = vec3(0.0);
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x)
        {
            const vec2 sample_uv = clamp(vec2(positions[x].x, positions[y].y) / extent,
                                         0.5 / extent, 1.0 - 0.5 / extent);
            value += textureLod(source, sample_uv, 0.0).rgb * weights[x].x * weights[y].y;
        }
    return clamp(value, vec3(0.0), vec3(65504.0));
}

vec3 ToYCoCg(vec3 color)
{
    return vec3(dot(color, vec3(0.25, 0.5, 0.25)),
                color.r * 0.5 - color.b * 0.5,
                color.g * 0.5 - (color.r + color.b) * 0.25);
}

vec3 FromYCoCg(vec3 color)
{
    return vec3(color.x + color.y - color.z, color.x + color.z,
                color.x - color.y - color.z);
}

// A bright/dark extremum across an axis is typical of undersampled slats.
// The second difference is zero on a ramp. Limit the correction on a lone step.
vec3 FilterMovingCoverage(ivec2 pixel, ivec2 extent, vec3 current,
                          float speed, out float strength)
{
    const ivec2 hi = extent - 1;
    const vec3 center = texelFetch(current_hdr, pixel, 0).rgb;
    const vec3 left = texelFetch(current_hdr, clamp(pixel - ivec2(1, 0), ivec2(0), hi), 0).rgb;
    const vec3 right = texelFetch(current_hdr, clamp(pixel + ivec2(1, 0), ivec2(0), hi), 0).rgb;
    const vec3 up = texelFetch(current_hdr, clamp(pixel - ivec2(0, 1), ivec2(0), hi), 0).rgb;
    const vec3 down = texelFetch(current_hdr, clamp(pixel + ivec2(0, 1), ivec2(0), hi), 0).rgb;
    const vec3 luma = vec3(0.2126, 0.7152, 0.0722);
    const float y = dot(center, luma);
    const vec2 a = vec2(dot(left, luma), dot(up, luma)) - y;
    const vec2 b = vec2(dot(right, luma), dot(down, luma)) - y;
    const vec2 peaks = max(sign(a * b), vec2(0)) * min(abs(a), abs(b));
    const bool horizontal = peaks.x > peaks.y;
    const float contrast = max(peaks.x, peaks.y) / (0.04 + max(y, max(peaks.x, peaks.y)));
    strength = smoothstep(0.04, 0.35, contrast) * smoothstep(0.01, 0.18, speed);
    const vec3 across = horizontal ? left + right : up + down;
    return mix(current, (2.0 * center + across) * 0.25, 0.8 * strength);
}

#if KP_RAY_QUERY
// Trace visibility only up to the gap between the two rasterized layers.
bool ForegroundHit(vec2 uv, float split_depth)
{
    const vec2 ndc = vec2(2.0 * uv.x - 1.0, 1.0 - 2.0 * uv.y);
    const vec4 a = options.inverse_view_projection * vec4(ndc, -1.0, 1.0);
    const vec4 b = options.inverse_view_projection * vec4(ndc, 0.0, 1.0);
    const vec3 origin = a.xyz / a.w;
    const vec3 direction = normalize(b.xyz / b.w - origin);
    const float start_depth = -(options.view * vec4(origin, 1.0)).z;
    const float end = (split_depth - start_depth) / -(options.view * vec4(direction, 0.0)).z;
    if (end <= 0.0)
        return false;
    rayQueryEXT query;
    rayQueryInitializeEXT(query, scene_tlas, gl_RayFlagsOpaqueEXT | gl_RayFlagsTerminateOnFirstHitEXT,
                          0xff, origin, 0.0, direction, end);
    while (rayQueryProceedEXT(query)) {}
    return rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionNoneEXT;
}

bool CrossesThinLayer(ivec2 pixel, ivec2 axis, ivec2 hi, vec4 identity, bool expanding)
{
    // A growing slat can end one pixel away on one side and two on the other.
    const bool left = texelFetch(current_identity, clamp(pixel - axis, ivec2(0), hi), 0) != identity;
    const bool right = texelFetch(current_identity, clamp(pixel + axis, ivec2(0), hi), 0) != identity;
    if (!expanding || (left && right))
        return left && right;
    return (left || texelFetch(current_identity, clamp(pixel - 2 * axis, ivec2(0), hi), 0) != identity) &&
           (right || texelFetch(current_identity, clamp(pixel + 2 * axis, ivec2(0), hi), 0) != identity);
}

// Only gather radiance and trace visibility for a thin run of coverage.
bool SampleMovingLayers(ivec2 guide, ivec2 extent, vec4 identity, float growth, out vec3 color)
{
    const ivec2 hi = extent - 1;
    const bool expanding = growth > 0.0;
    if (identity == vec4(0.0) ||
        !(CrossesThinLayer(guide, ivec2(0, 1), hi, identity, expanding) ||
          CrossesThinLayer(guide, ivec2(1, 0), hi, identity, expanding) ||
          CrossesThinLayer(guide, ivec2(1, 1), hi, identity, false) ||
          CrossesThinLayer(guide, ivec2(1, -1), hi, identity, false)))
        return false;

    vec4 other = vec4(0.0);
    vec3 radiance[2] = vec3[2](vec3(0.0), vec3(0.0));
    vec2 weights = vec2(0.0);
    vec2 depths = vec2(0.0);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
        {
            const ivec2 tap = clamp(guide + ivec2(x, y), ivec2(0), hi);
            const vec4 id = texelFetch(current_identity, tap, 0);
            if (id == vec4(0.0))
                return false;
            const int layer = id == identity ? 0 : 1;
            if (layer == 1)
            {
                if (other != vec4(0.0) && other != id)
                    return false;
                other = id;
            }
            const ivec2 hdr_pixel = ivec2(tap.x, hi.y - tap.y);
            // At larger scales a layer can have several differently lit facets.
            const vec2 offset = vec2(x, y) - options.values.zw * vec2(extent);
            const float weight = mix(1.0, 1.0 / (0.25 + dot(offset, offset)), growth);
            radiance[layer] += weight * texelFetch(current_hdr, hdr_pixel, 0).rgb;
            depths[layer] += weight * texelFetch(motion_depth_validity, tap, 0).z;
            weights[layer] += weight;
        }
    if (weights.y == 0.0)
        return false;
    depths /= weights;
    if (min(depths.x, depths.y) <= 0.0 || abs(depths.x - depths.y) < 0.015 * min(depths.x, depths.y))
        return false;
    const float split_depth = (depths.x + depths.y) * 0.5;
    // Eight stratified samples on the stable output grid.
    const int columns[8] = int[8](2, 5, 0, 3, 6, 1, 4, 7);
    float coverage = 0.0;
    for (int i = 0; i < 8; ++i)
    {
        const vec2 offset = (vec2(columns[i], i) + 0.5) / 8.0;
        if (ForegroundHit((vec2(guide) + offset) / vec2(extent), split_depth))
            coverage += 0.125;
    }
    color = mix(radiance[0] / weights.x, radiance[1] / weights.y,
                depths.x < depths.y ? 1.0 - coverage : coverage);
    return true;
}

// Resolve alternating visibility as an area signal only inside a
// depth-coherent patch. A single edge fails the opposed-pair test.
bool FilterMovingBands(ivec2 guide, ivec2 extent, vec4 identity, vec3 normal,
                        vec4 motion, vec3 center, bool unstable, out vec3 filtered)
{
    const ivec2 offsets[4] = ivec2[4](ivec2(3, 1), ivec2(-1, 3), ivec2(4, -2), ivec2(2, 4));
    vec3 sum = 2.0 * center;
    float weight = 2.0;
    bool repeated = false;
    for (int i = 0; i < 4; ++i)
    {
        const ivec2 a = clamp(guide - offsets[i], ivec2(0), extent - 1);
        const ivec2 b = clamp(guide + offsets[i], ivec2(0), extent - 1);
        const vec4 ma = texelFetch(motion_depth_validity, a, 0);
        const vec4 mb = texelFetch(motion_depth_validity, b, 0);
        if (min(ma.w, mb.w) < 0.5 || max(abs(ma.z - motion.z), abs(mb.z - motion.z)) > motion.z * 0.06 ||
            max(length((ma.xy - motion.xy) * vec2(extent)), length((mb.xy - motion.xy) * vec2(extent))) > 0.75)
            continue;
        const bool change_a = texelFetch(current_identity, a, 0) != identity ||
                              dot(texelFetch(current_normal, a, 0).xyz, normal) < 0.65;
        const bool change_b = texelFetch(current_identity, b, 0) != identity ||
                              dot(texelFetch(current_normal, b, 0).xyz, normal) < 0.65;
        if (change_a && change_b)
            repeated = true;
        sum += texelFetch(current_hdr, ivec2(a.x, extent.y - 1 - a.y), 0).rgb +
               texelFetch(current_hdr, ivec2(b.x, extent.y - 1 - b.y), 0).rgb;
        weight += 2.0;
    }
    filtered = sum / weight;
    return weight >= 6.0 && (repeated || unstable);
}
#endif

// A repeating mesh can alias to a solid patch wider than the clamp window.
// Require the previous layer to bracket the patch and move with the center.
bool FindAlternatingLayer(ivec2 guide, ivec2 extent, vec2 velocity, vec4 prior_id,
                          vec3 prior_normal, float prior_depth, out vec3 layer_color)
{
    const ivec2 axes[2] = ivec2[2](ivec2(0, 1), ivec2(1, 0));
    for (int axis = 0; axis < 2; ++axis)
        for (int radius = 2; radius <= 4; ++radius)
        {
            const ivec2 offset = axes[axis] * radius;
            const ivec2 a = clamp(guide - offset, ivec2(0), extent - 1);
            const ivec2 b = clamp(guide + offset, ivec2(0), extent - 1);
            if (texelFetch(current_identity, a, 0) != prior_id ||
                texelFetch(current_identity, b, 0) != prior_id)
                continue;
            const vec4 normal_a = texelFetch(current_normal, a, 0);
            const vec4 normal_b = texelFetch(current_normal, b, 0);
            if (abs((normal_a.w + normal_b.w) * 0.5 - prior_depth) > max(0.02, prior_depth * 0.02) ||
                max(dot(normal_a.xyz, prior_normal), dot(normal_b.xyz, prior_normal)) < 0.85)
                continue;
            const vec4 other = texelFetch(motion_depth_validity, a, 0);
            if (other.w <= 0.5 || length((other.xy - velocity) * vec2(extent)) > 1.5)
                continue;
            const ivec2 pixel = ivec2(guide.x, extent.y - 1 - guide.y);
            layer_color = 0.5 * (texelFetch(current_hdr, clamp(pixel - offset, ivec2(0), extent - 1), 0).rgb +
                                 texelFetch(current_hdr, clamp(pixel + offset, ivec2(0), extent - 1), 0).rgb);
            return true;
        }
    return false;
}

// If a whole neighborhood samples the same stripe, its range collapses.
// Extend it only by contrast seen on both sides of a repeating feature.
void ExpandStripeBounds(ivec2 pixel, ivec2 extent, inout float low, inout float high)
{
    const ivec2 axes[2] = ivec2[2](ivec2(0, 1), ivec2(1, 0));
    for (int axis = 0; axis < 2; ++axis)
        for (int radius = 2; radius <= 6; radius += 2)
        {
            const ivec2 offset = axes[axis] * radius;
            const ivec2 a = clamp(pixel - offset, ivec2(0), extent - 1);
            const ivec2 b = clamp(pixel + offset, ivec2(0), extent - 1);
            const float ya = ToYCoCg(texelFetch(current_hdr, a, 0).rgb).x;
            const float yb = ToYCoCg(texelFetch(current_hdr, b, 0).rgb).x;
            low = min(low, max(ya, yb));
            high = max(high, min(ya, yb));
        }
}

void main()
{
    const ivec2 extent = textureSize(current_hdr, 0);
    vec2 current_uv = frag_texcoord;
#if KP_GRAPHICS_API_VULKAN
    // Preserve SceneHdr orientation across this extra fullscreen pass.
    current_uv.y = 1.0 - current_uv.y;
#endif
    const ivec2 pixel = clamp(ivec2(current_uv * vec2(extent)),
                              ivec2(0), extent - ivec2(1));
    const ivec2 guide_pixel = clamp(ivec2(frag_texcoord * vec2(extent)),
                                   ivec2(0), extent - ivec2(1));
    const vec4 motion = texelFetch(motion_depth_validity, guide_pixel, 0);
    const vec4 normal_depth = texelFetch(current_normal, guide_pixel, 0);
    const vec3 normal = length(normal_depth.xyz) > 1e-6
        ? normalize(normal_depth.xyz) : vec3(0.0, 0.0, 1.0);
    const vec2 current_jitter = vec2(options.values.z, -options.values.w);
    const vec2 half_texel = 0.5 / vec2(extent);
    const vec2 current_sample_uv = clamp(current_uv + current_jitter,
                                         half_texel, 1.0 - half_texel);
    const vec3 current = max(textureLod(current_hdr, current_sample_uv, 0.0).rgb,
                             vec3(0.0));
    vec3 resolved = current;
    const bool valid_history = options.values.x > 0.5;
    float speed = motion.w > 0.5 ? min(length(motion.xy * vec2(extent)), 8.0) : 0.0;
    // Alpha packs speed (0..8), luma phase (16/32) and near-surface growth (64).
    // Negative values mark unresolved facets.
    float phase = 0.0;
    bool growing_surface = false;
    bool alternating_faces = false;
    const bool still = valid_history && options.stationary.x > 0.5;
    if (still)
    {
        const vec4 prior = texelFetch(previous_history, pixel, 0);
        phase = floor(mod(abs(prior.a), 64.0) / 16.0);
        speed = mod(abs(prior.a), 16.0) * (prior.a < 0.0 ? 0.62 : 0.45);
        if (speed < 0.05)
            phase = 0.0;
        alternating_faces = prior.a < 0.0 && speed > 0.01;
        // A growing surface needs faster recovery across both slats and gaps.
        growing_surface = prior.a >= 64.0 && speed >= 0.05;
        const float hold_limit = growing_surface ? min(options.values.y, 0.75) :
            options.values.y * (alternating_faces ? 1.085 : 1.0);
        const float hold_weight = hold_limit * smoothstep(0.002, 0.025, speed);
        resolved = mix(current, prior.rgb, clamp(max(options.stationary.y, hold_weight), 0.0, 64.0 / 65.0));
    }
    else if (valid_history && motion.w > 0.5)
    {
        // History is on the unjittered output grid; motion removed jitter once.
        const vec2 previous_uv = current_uv + vec2(motion.x, -motion.y);
        float edge_strength = 0.0;
        if (speed > 0.01)
            resolved = FilterMovingCoverage(pixel, extent, current, speed, edge_strength);
        const vec4 identity = texelFetch(current_identity, guide_pixel, 0);
        float band_weight = 0.0;
        vec3 band_color = vec3(0.0);
        float visibility_weight = 0.0;
        vec3 coverage_color = current;
        float minification = 0.0;
        float expansion = 0.0;
#if KP_RAY_QUERY
        const bool orthographic = abs(options.inverse_view_projection[2].w) < 1e-6;
        // A growing layer needs fresh coverage at its new scale.
        if (!orthographic)
            expansion = smoothstep(0.002, 0.008, (normal_depth.w - motion.z) / max(motion.z, 0.001));
        // Fade in the wider filter as the footprint grows from 42 to 70 mm.
        const float pixel_span = 2.0 * length(options.inverse_view_projection[1].xyz) / float(extent.y);
        const float pixel_metres = pixel_span * (orthographic ? 1.0 : motion.z);
        minification = smoothstep(0.042, 0.070, pixel_metres);
        const float growth = expansion * (1.0 - minification);
        growing_surface = growth > 0.5;
#endif
        if (all(greaterThanEqual(previous_uv, vec2(0.0))) &&
            all(lessThanEqual(previous_uv, vec2(1.0))))
        {
            const ivec2 prior_pixel = clamp(ivec2(previous_uv * vec2(extent)),
                                            ivec2(0), extent - ivec2(1));
            const vec4 prior_meta = texelFetch(previous_metadata, prior_pixel, 0);
            const vec4 prior_identity = texelFetch(previous_identity, prior_pixel, 0);
            const float depth_tolerance = max(0.02, normal_depth.w * 0.02);
            const float prior_depth = DecodeHistoryDepth(prior_meta);
            const float depth_delta = abs(prior_depth - normal_depth.w);
            const vec3 prior_normal = DecodeHistoryNormal(prior_meta);
            const bool identity_valid = any(greaterThan(identity, vec4(0.0)));
            const bool same_surface = identity_valid && identity == prior_identity &&
                normal_depth.w > 0.0 && depth_delta <= depth_tolerance;
            const vec4 prior_sample = texelFetch(previous_history, prior_pixel, 0);
            const float signed_speed = prior_sample.a;
            const float prior_phase = floor(mod(abs(signed_speed), 64.0) / 16.0);
            const float normal_agreement = dot(prior_normal, normal);
            const float current_y = ToYCoCg(current).x;
            const float prior_y = ToYCoCg(prior_sample.rgb).x;
            const float delta = current_y / (1.0 + current_y) - prior_y / (1.0 + prior_y);
            if (abs(delta) > 0.015)
                phase = delta > 0.0 ? 1.0 : 2.0;
            const bool flickering = phase > 0.0 && prior_phase > 0.0 && phase != prior_phase;
            // Unresolved facets can alternate even when no background is visible.
            // Carry that evidence across a short hold in the sign of speed.
            alternating_faces = same_surface && speed > 0.1 &&
                depth_delta < normal_depth.w * 0.005 &&
                (normal_agreement < 0.75 || signed_speed < 0.0 || (minification > 0.0 && flickering));
#if KP_RAY_QUERY
            if (minification > 0.0 && speed > 0.1 && identity_valid &&
                prior_identity != vec4(0.0) && depth_delta < normal_depth.w * 0.05)
            {
                vec3 filtered_current;
                const bool unstable = identity != prior_identity || normal_agreement < 0.75 ||
                    flickering || (signed_speed < 0.0 && abs(delta) > 0.006);
                if (FilterMovingBands(guide_pixel, extent, identity, normal, motion, current,
                                      unstable, filtered_current))
                {
                    const vec3 history = textureLod(previous_history, previous_uv, 0.0).rgb;
                    const float weight = min(0.98, options.values.y * 1.085);
                    band_color = mix(filtered_current, history, weight);
                    band_weight = minification;
                    if (band_weight >= 1.0)
                    {
                        out_resolved = vec4(band_color, -(speed + 16.0 * phase));
                        out_metadata = EncodeHistoryMetadata(normal, motion.z);
                        out_identity = identity;
                        return;
                    }
                }
            }
            if (speed > 0.25)
            {
                vec3 layer_color;
                if (SampleMovingLayers(guide_pixel, extent, identity, growth, layer_color))
                {
                    visibility_weight = smoothstep(0.25, 1.5, speed);
                    coverage_color = mix(current, layer_color, visibility_weight);
                    resolved = mix(resolved, layer_color, visibility_weight);
                }
            }
#endif
            bool supported = same_surface && (normal_agreement >= 0.85 || alternating_faces);
            const float fast_motion = smoothstep(1.0, 2.5, speed);
            bool mixed_coverage = false;
            // A jittered sample can switch layers within a moving pixel. Only
            // reuse the old layer if it is still visible and moving with us.
            if (!supported && identity_valid && normal_depth.w > 0.0 &&
                (same_surface || (fast_motion > 0.0 && prior_identity != vec4(0.0))))
            {
                for (int y = -1; y <= 1 && !supported; ++y)
                    for (int x = -1; x <= 1 && !supported; ++x)
                    {
                        const ivec2 tap = clamp(guide_pixel + ivec2(x, y), ivec2(0), extent - 1);
                        if (texelFetch(current_identity, tap, 0) != prior_identity)
                            continue;
                        const vec4 neighbor = texelFetch(current_normal, tap, 0);
                        if (abs(neighbor.w - prior_depth) > max(0.02, prior_depth * 0.02) ||
                            dot(neighbor.xyz, prior_normal) < 0.85)
                            continue;
                        const vec4 velocity = texelFetch(motion_depth_validity, tap, 0);
                        if (velocity.w > 0.5 && length((velocity.xy - motion.xy) * vec2(extent)) < 1.5)
                        {
                            supported = true;
                            mixed_coverage = !same_surface;
                        }
                    }
            }
            vec3 layer_bound = current;
            if (!supported && fast_motion > 0.0 && identity_valid &&
                prior_identity != vec4(0.0) && prior_identity != identity)
            {
                vec3 alternate;
                if (FindAlternatingLayer(guide_pixel, extent, motion.xy, prior_identity,
                                         prior_normal, prior_depth, alternate))
                {
                    supported = true;
                    mixed_coverage = true;
                    layer_bound = alternate;
                }
            }
            bool footprint_match = false;
            vec3 matched_color = vec3(0);
            float matched_weight = 0.0;
            if (!supported && identity_valid && normal_depth.w > 0.0 && speed > 0.0)
            {
                const vec2 position = previous_uv * vec2(extent) - 0.5;
                const ivec2 base = ivec2(floor(position));
                const vec2 fraction = fract(position);
                for (int y = 0; y < 2; ++y)
                    for (int x = 0; x < 2; ++x)
                    {
                        const ivec2 tap = clamp(base + ivec2(x, y), ivec2(0), extent - 1);
                        if (all(equal(texelFetch(previous_identity, tap, 0), identity)))
                        {
                            const vec4 meta = texelFetch(previous_metadata, tap, 0);
                            if (abs(DecodeHistoryDepth(meta) - normal_depth.w) <= depth_tolerance &&
                                dot(DecodeHistoryNormal(meta), normal) >= 0.85)
                            {
                                footprint_match = true;
                                if (fast_motion > 0.0)
                                {
                                    const vec2 w = mix(1.0 - fraction, fraction, vec2(x, y));
                                    matched_color += w.x * w.y * texelFetch(previous_history, tap, 0).rgb;
                                    matched_weight += w.x * w.y;
                                }
                            }
                        }
                    }
            }
            if (supported || footprint_match)
            {
                vec3 neighborhood_min = ToYCoCg(layer_bound);
                vec3 neighborhood_max = neighborhood_min;
                for (int y = -1; y <= 1; ++y)
                    for (int x = -1; x <= 1; ++x)
                    {
                        const ivec2 sample_pixel = clamp(pixel + ivec2(x, y),
                                                         ivec2(0), extent - ivec2(1));
                        const vec3 sample_color = ToYCoCg(max(
                            texelFetch(current_hdr, sample_pixel, 0).rgb, vec3(0.0)));
                        neighborhood_min = min(neighborhood_min, sample_color);
                        neighborhood_max = max(neighborhood_max, sample_color);
                    }
                vec3 history = SampleCatmullRom(previous_history, previous_uv);
                if (matched_weight > 1e-4)
                    history = mix(history, matched_color / matched_weight, fast_motion);
                if (visibility_weight > 0.0 && minification < 1.0)
                {
                    const vec2 dx = vec2(1.0 / float(extent.x), 0.0);
                    const vec2 dy = vec2(0.0, 1.0 / float(extent.y));
                    const vec3 surround = 0.25 * (
                        textureLod(previous_history, previous_uv - dx, 0.0).rgb +
                        textureLod(previous_history, previous_uv + dx, 0.0).rgb +
                        textureLod(previous_history, previous_uv - dy, 0.0).rgb +
                        textureLod(previous_history, previous_uv + dy, 0.0).rgb);
                    history += (history - surround) * (0.18 * visibility_weight * (1.0 - minification));
                }
                const vec3 prior_ycocg = ToYCoCg(history);
                if (speed > 0.25 && supported &&
                    (prior_ycocg.x < neighborhood_min.x || prior_ycocg.x > neighborhood_max.x))
                    ExpandStripeBounds(pixel, extent, neighborhood_min.x, neighborhood_max.x);
                vec3 bounded = clamp(prior_ycocg, neighborhood_min, neighborhood_max);
                if (alternating_faces)
                {
                    bounded.x = mix(bounded.x, prior_ycocg.x, mix(0.96, 1.0, minification));
                    alternating_faces = normal_agreement < 0.75 ||
                        abs(prior_ycocg.x - ToYCoCg(current).x) > 0.04 * (0.1 + prior_ycocg.x);
                }
                const vec3 prior = max(FromYCoCg(bounded), vec3(0.0));
                // Compress HDR during filtering so bright subpixel samples stay bounded.
                const float prior_speed = mod(abs(signed_speed), 16.0);
                const float motion_agreement = 1.0 / (1.0 + abs(speed - prior_speed));
                const float weight = options.values.y * (1.0 + edge_strength *
                    (0.05 * motion_agreement - 0.15 * (1.0 - motion_agreement)));
                const vec3 filtered = mix(resolved / (1.0 + resolved), prior / (1.0 + prior),
                                           clamp(weight, 0.0, footprint_match ? 0.78 : 0.95));
                resolved = min(filtered / max(1.0 - filtered, vec3(1e-5)), vec3(65504.0));
                // Coverage is a linear radiance average. Recover that average on
                // fast, high-frequency geometry; retain the HDR limiter elsewhere.
                const float coverage = alternating_faces ? 1.0 : max(visibility_weight,
                    fast_motion * (footprint_match || mixed_coverage ? 1.0 : edge_strength));
                float history_limit = min(options.values.y,
                    footprint_match ? mix(0.62, 0.9, smoothstep(0.0, 0.4, matched_weight)) : 0.94);
                if (alternating_faces)
                    history_limit = min(options.values.y * (1.0 + 0.07 * minification), 0.975);
                if (visibility_weight > 0.0 && minification < 1.0)
                    history_limit = mix(history_limit, min(history_limit, mix(0.75, 0.15, expansion)),
                                        visibility_weight * (1.0 - minification));
                resolved = mix(resolved, mix(coverage_color, prior, history_limit), coverage);
            }
        }
        resolved = mix(resolved, band_color, band_weight);
        alternating_faces = alternating_faces || band_weight > 0.5;
    }
    const float history_state = speed + 16.0 * phase + (growing_surface ? 64.0 : 0.0);
    out_resolved = vec4(resolved, alternating_faces ? -history_state : history_state);
    out_metadata = EncodeHistoryMetadata(normal, motion.z);
    out_identity = texelFetch(current_identity, guide_pixel, 0);
}
