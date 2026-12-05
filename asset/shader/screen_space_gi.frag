#version 450
#if KP_GRAPHICS_API_VULKAN
#extension GL_EXT_control_flow_attributes : require
#define KP_TRACE_LOOP [[dont_unroll]]
#else
#define KP_TRACE_LOOP
#endif

#if KP_SSGI_TRACE
layout(binding = 0) uniform sampler2D depth0;
layout(binding = 1) uniform sampler2D depth2;
layout(binding = 2) uniform sampler2D depth4;
layout(binding = 3) uniform sampler2D depth6;
layout(binding = 4) uniform sampler2D surface_normal;
layout(binding = 5) uniform sampler2D surface_identity;
layout(binding = 6) uniform sampler2D surface_albedo;
layout(binding = 7) uniform sampler2D surface_material;
layout(binding = 8) uniform sampler2D diffuse_source;
layout(binding = 9) uniform sampler2D diffuse_fallback;
layout(location = 1) out vec4 out_metadata;
#if KP_SCREEN_PROBE_TRACE
vec4 out_unknown;
#else
layout(location = 2) out vec4 out_unknown;
#endif
#if KP_SSGI_MASKED
layout(binding = 10) uniform sampler2D probe_acceptance;
#if KP_WORLD_GI
layout(binding=11) uniform sampler2D world_irradiance;
layout(std140,binding=12) uniform SsgiConstants
#else
layout(std140, binding = 11) uniform SsgiConstants
#endif
#else
layout(std140, binding = 10) uniform SsgiConstants
#endif
#else
layout(binding = 0) uniform sampler2D source_irradiance;
layout(binding = 1) uniform sampler2D receiver_metadata;
layout(binding = 2) uniform sampler2D surface_normal;
layout(binding = 3) uniform sampler2D surface_identity;
layout(binding = 4) uniform sampler2D depth0;
layout(std140, binding = 5) uniform SsgiConstants
#endif
{
    mat4 projection;
    mat4 inverse_projection;
    mat4 view;
    vec4 extent;
    vec4 trace_settings;
    vec4 depth_levels;
    vec4 policy;
    vec4 filter_settings;
#if KP_SCREEN_PROBE_TRACE
    vec4 probe_extent;
    vec4 output_extent;
    vec4 directions[256];
    vec4 normalization[3];
#endif
} gi;
layout(location = 0) out vec4 out_irradiance;

const float PI = 3.14159265358979323846;
const int HIT = 1, EXIT_SCREEN = 2, NEAR_PLANE = 3, DISTANCE_LIMIT = 4;
const int STEP_LIMIT = 5, EMPTY_SCREEN = 6, BACKFACE = 7, INVALID_RAY = 8;

bool finite3(vec3 v) { return !any(isnan(v)) && !any(isinf(v)); }
bool valid_interval(vec2 v)
{
    return !any(isnan(v)) && !any(isinf(v)) && v.x >= 0.0 && v.y > 0.0 && v.x <= v.y;
}

ivec2 geometry_pixel(ivec2 top, ivec2 size)
{
#if !KP_GRAPHICS_API_VULKAN
    top.y = size.y - 1 - top.y;
#endif
    return top;
}

// HDR intermediates retain the existing fullscreen-lighting orientation.
ivec2 radiance_pixel(ivec2 top, ivec2 size) { return ivec2(top.x, size.y - 1 - top.y); }
ivec2 fragment_top(ivec2 size) { return ivec2(int(gl_FragCoord.x), size.y - 1 - int(gl_FragCoord.y)); }

vec2 load_depth(ivec2 top)
{
    return texelFetch(depth0, geometry_pixel(top, ivec2(gi.extent.xy)), 0).rg;
}

vec3 view_position(ivec2 top, float depth)
{
    vec2 uv = (vec2(top) + 0.5) / gi.extent.xy;
    vec4 point = gi.inverse_projection * vec4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
    vec3 position = point.xyz / point.w;
    if (gi.policy.z > 0.5) position.z = -depth;
    else position *= depth / max(-position.z, 1e-8);
    return position;
}

bool surface(ivec2 top, out vec3 position, out vec3 normal, out vec4 identity)
{
    position = normal = vec3(0.0); identity = vec4(0.0);
    if (any(lessThan(top, ivec2(0))) || any(greaterThanEqual(top, ivec2(gi.extent.xy)))) return false;
    vec2 interval = load_depth(top);
    if (!valid_interval(interval)) return false;
    ivec2 pixel = geometry_pixel(top, ivec2(gi.extent.xy));
    normal = (gi.view * vec4(texelFetch(surface_normal, pixel, 0).xyz, 0.0)).xyz;
    float length_squared = dot(normal, normal);
    if (!finite3(normal) || length_squared < 1e-8) return false;
    normal *= inversesqrt(length_squared);
    identity = texelFetch(surface_identity, pixel, 0);
    position = view_position(top, interval.x);
    return finite3(position);
}

#if KP_SSGI_TRACE
vec2 interval_at(int index, ivec2 top)
{
    if (index == 3) return texelFetch(depth6, geometry_pixel(top, textureSize(depth6, 0)), 0).rg;
    if (index == 2) return texelFetch(depth4, geometry_pixel(top, textureSize(depth4, 0)), 0).rg;
    if (index == 1) return texelFetch(depth2, geometry_pixel(top, textureSize(depth2, 0)), 0).rg;
    return texelFetch(depth0, geometry_pixel(top, textureSize(depth0, 0)), 0).rg;
}

uint hash_pixel(uvec2 p)
{
    uint v = p.x * 0x9e3779b9u ^ p.y * 0x85ebca6bu;
    v ^= v >> 16; v *= 0x7feb352du; v ^= v >> 15;
    return v;
}

vec3 cosine_direction(int sample_index, int count, ivec2 pixel, vec3 normal)
{
    float sequence = gi.filter_settings.z;
    float offset = sequence == 0.0 ? 0.5 : fract(sequence * 0.569840291);
    float radius_squared = (float(sample_index) + offset) / float(count);
    float phase = float(hash_pixel(uvec2(pixel)) & 65535u) / 65536.0;
    float angle = 2.0 * PI * fract(float(sample_index) * 0.61803398875 + phase + sequence * 0.754877666);
    vec3 axis = abs(normal.z) < 0.999 ? vec3(0, 0, 1) : vec3(0, 1, 0);
    vec3 tangent = normalize(cross(axis, normal));
    vec3 bitangent = cross(normal, tangent);
    return normalize(sqrt(radius_squared) * (cos(angle) * tangent + sin(angle) * bitangent)
                     + sqrt(1.0 - radius_squared) * normal);
}

float ray_depth(vec3 q0, vec3 dq, float k0, float dk, float s)
{
    return -(q0.z + dq.z * s) / (k0 + dk * s);
}

float depth_crossing(vec3 q0, vec3 dq, float k0, float dk, float depth)
{
    float denominator = dq.z + depth * dk;
    return abs(denominator) > 1e-10 ? (-depth * k0 - q0.z) / denominator : -1.0;
}

int trace_ray(vec3 origin, vec3 direction, float minimum_distance, out ivec2 hit_pixel, out int iterations)
{
    hit_pixel = ivec2(0); iterations = 0;
    if (!finite3(origin) || !finite3(direction) || -origin.z <= gi.policy.x) return INVALID_RAY;
    float distance = gi.trace_settings.z;
    int terminal = DISTANCE_LIMIT;
    if (direction.z > 1e-8)
    {
        float near_distance = (-gi.policy.x * 1.001 - origin.z) / direction.z;
        if (near_distance < distance) { distance = max(near_distance, 0.0); terminal = NEAR_PLANE; }
    }
    if (distance <= minimum_distance) return terminal;
    vec3 end = origin + direction * distance;
    vec4 a = gi.projection * vec4(origin, 1.0), b = gi.projection * vec4(end, 1.0);
    if (a.w <= 1e-8 || b.w <= 1e-8) return INVALID_RAY;
    vec2 uv0 = a.xy / a.w * vec2(0.5, -0.5) + 0.5;
    vec2 delta = b.xy / b.w * vec2(0.5, -0.5) + 0.5 - uv0;
    if (any(lessThan(uv0, vec2(0))) || any(greaterThanEqual(uv0, vec2(1)))) return EXIT_SCREEN;
    float limit = 1.0;
    for (int axis = 0; axis < 2; ++axis)
    {
        if (abs(delta[axis]) < 1e-10) continue;
        float boundary = delta[axis] > 0.0 ? 1.0 : 0.0;
        float crossing = (boundary - uv0[axis]) / delta[axis];
        if (crossing < limit) { limit = max(crossing, 0.0); terminal = EXIT_SCREEN; }
    }
    float k0 = 1.0 / a.w, dk = 1.0 / b.w - k0;
    vec3 q0 = origin * k0, dq = end / b.w - q0;
    float epsilon_s = max(1e-7, 1e-4 / max(max(abs(delta.x * gi.extent.x), abs(delta.y * gi.extent.y)), 1.0));
    int highest = gi.policy.w > 0.5 ? 0 : int(gi.filter_settings.y);
    int level = highest;
    float s = 0.0;
    bool saw_surface = false, rejected_facing = false;
    KP_TRACE_LOOP for (int iteration = 0; iteration < int(gi.trace_settings.y); ++iteration)
    {
        if (s >= limit - epsilon_s)
            return terminal == DISTANCE_LIMIT && !saw_surface ? EMPTY_SCREEN : rejected_facing && terminal == DISTANCE_LIMIT ? BACKFACE : terminal;
        iterations = iteration + 1;
        vec2 pixel = (uv0 + delta * s) * gi.extent.xy;
        if (any(lessThan(pixel, vec2(0))) || any(greaterThanEqual(pixel, gi.extent.xy))) return EXIT_SCREEN;
        int shift = int(gi.depth_levels[level]);
        float cell_size = float(1 << shift);
        ivec2 cell = ivec2(floor(pixel / cell_size));
        float exit_s = limit;
        for (int axis = 0; axis < 2; ++axis)
        {
            if (abs(delta[axis]) < 1e-10) continue;
            float boundary = float(cell[axis] + (delta[axis] > 0.0 ? 1 : 0)) * cell_size;
            boundary = clamp(boundary, 0.0, gi.extent[axis]);
            float crossing = (boundary / gi.extent[axis] - uv0[axis]) / delta[axis];
            if (crossing > s + epsilon_s * 0.1) exit_s = min(exit_s, crossing);
        }
        float begin_depth = ray_depth(q0, dq, k0, dk, s);
        float end_depth = ray_depth(q0, dq, k0, dk, exit_s);
        vec2 interval = interval_at(level, cell);
        bool valid = valid_interval(interval);
        saw_surface = saw_surface || valid;
        float thickness = min(0.10, max(0.02, interval.y * 0.002));
        bool overlaps = valid && max(begin_depth, end_depth) >= interval.x - thickness
                        && min(begin_depth, end_depth) <= interval.y + thickness;
        if (overlaps && level > 0) { --level; continue; }
        if (overlaps)
        {
            float candidate = s;
            if (begin_depth < interval.x) candidate = depth_crossing(q0, dq, k0, dk, interval.x);
            else if (begin_depth > interval.y + thickness) candidate = depth_crossing(q0, dq, k0, dk, interval.y + thickness);
            if (candidate >= s - epsilon_s && candidate <= exit_s + epsilon_s)
            {
                vec3 hit = (q0 + dq * candidate) / (k0 + dk * candidate);
                float travel = dot(hit - origin, direction);
                ivec2 top = ivec2(floor(pixel));
                vec3 position, normal; vec4 identity;
                if (travel > minimum_distance && travel <= distance && surface(top, position, normal, identity))
                {
                    if (dot(normal, -direction) > 0.05) { hit_pixel = top; return HIT; }
                    rejected_facing = true;
                }
            }
        }
        s = max(exit_s + epsilon_s, s + epsilon_s);
        level = min(level + 1, highest);
    }
    return STEP_LIMIT;
}

#if KP_SCREEN_PROBE_TRACE
void main()
{
    out_irradiance = out_metadata = out_unknown = vec4(0);
    ivec2 pixel = fragment_top(ivec2(gi.output_extent.xy));
    int direction_size = int(gi.probe_extent.w);
    ivec2 tile = pixel / direction_size, local = pixel % direction_size;
    vec4 anchor = texelFetch(surface_albedo, radiance_pixel(tile, ivec2(gi.probe_extent.xy)), 0);
    int code = int(anchor.r + 0.5) - 1;
    if (gi.trace_settings.w < 0.5 || code < 0) return;
    ivec2 receiver = tile * 16 + ivec2(code % 16, code / 16);
    vec3 position, normal; vec4 identity;
    if (!surface(receiver, position, normal, identity)) return;
    float angle = 2.0 * PI * float(hash_pixel(uvec2(tile)) & 65535u) / 65536.0;
    vec3 world_direction = gi.directions[local.y * direction_size + local.x].xyz;
    world_direction.xy = mat2(cos(angle), sin(angle), -sin(angle), cos(angle)) * world_direction.xy;
    vec3 direction = normalize((gi.view * vec4(world_direction, 0)).xyz);
    float bias = min(0.05, max(0.01, -position.z * 0.001));
    ivec2 hit; int iterations;
    int outcome = trace_ray(position + normal * bias, direction, bias * 1.5, hit, iterations);
    vec3 radiance = outcome == HIT ? max(texelFetch(diffuse_source, radiance_pixel(hit, ivec2(gi.extent.xy)), 0).rgb, vec3(0)) : vec3(0);
    out_irradiance = vec4(finite3(radiance) ? min(radiance, vec3(65504)) : vec3(0), outcome == HIT ? 1.0 : 0.0);
    out_metadata = vec4(float(iterations) / gi.trace_settings.y, float(outcome), 1, outcome == HIT ? 1 : 0);
}
#else
void main()
{
    out_irradiance = out_metadata = out_unknown = vec4(0.0);
    ivec2 half_pixel = fragment_top(ivec2(gi.extent.zw));
#if KP_SSGI_MASKED
    if (texelFetch(probe_acceptance, radiance_pixel(half_pixel, ivec2(gi.extent.zw)), 0).r > 0.5) discard;
#endif
    ivec2 receiver = half_pixel * 2;
    int selection = -1; float nearest = 3.402823e38;
    for (int y = 0; y < 2; ++y) for (int x = 0; x < 2; ++x)
    {
        ivec2 top = half_pixel * 2 + ivec2(x, y);
        if (any(greaterThanEqual(top, ivec2(gi.extent.xy)))) continue;
        vec2 depth = load_depth(top);
        if (valid_interval(depth) && depth.x < nearest)
        { receiver = top; selection = y * 2 + x; nearest = depth.x; }
    }
    if (selection < 0) return;
    out_metadata.r = float(selection + 1);
    vec3 position, normal; vec4 identity;
    if (gi.trace_settings.w < 0.5 || !surface(receiver, position, normal, identity))
    {
#if KP_SSGI_MASKED
        out_metadata = vec4(0);
#endif
        return;
    }
    ivec2 native = geometry_pixel(receiver, ivec2(gi.extent.xy));
    vec3 albedo = max(texelFetch(surface_albedo, native, 0).rgb, vec3(0));
    float metallic = clamp(texelFetch(surface_material, native, 0).r, 0.0, 1.0);
    vec3 rho = (1.0 - mix(vec3(0.04), albedo, metallic)) * (1.0 - metallic) * albedo;
    vec3 fallback = max(texelFetch(diffuse_fallback, radiance_pixel(receiver, ivec2(gi.extent.xy)), 0).rgb, vec3(0));
    vec3 unknown_radiance = vec3(rho.r > 1e-5 ? fallback.r / rho.r : 0.0,
                                 rho.g > 1e-5 ? fallback.g / rho.g : 0.0,
                                 rho.b > 1e-5 ? fallback.b / rho.b : 0.0);
#if KP_WORLD_GI
    vec4 world=texelFetch(world_irradiance,radiance_pixel(half_pixel,ivec2(gi.extent.zw)),0);
    unknown_radiance=mix(unknown_radiance,max(world.rgb,vec3(0))/PI,clamp(world.a,0,1));
#endif
    float bias = min(0.05, max(0.01, nearest * 0.001));
    int count = int(gi.trace_settings.x), hits = 0, steps = 0;
    int outcomes[9]; for (int i = 0; i < 9; ++i) outcomes[i] = 0;
    vec3 sum = vec3(0);
    KP_TRACE_LOOP for (int ray = 0; ray < count; ++ray)
    {
        vec3 direction = cosine_direction(ray, count, receiver, normal);
        ivec2 hit; int iterations;
        int outcome = trace_ray(position + normal * bias, direction, bias * 1.5, hit, iterations);
        ++outcomes[outcome]; steps += iterations;
        if (outcome == HIT)
        { ++hits; sum += max(texelFetch(diffuse_source, radiance_pixel(hit, ivec2(gi.extent.xy)), 0).rgb, vec3(0)); }
        else sum += unknown_radiance;
    }
    vec3 irradiance = min(sum * (PI / float(count)), vec3(65504.0));
    // A valid diffuse fallback sample still belongs in the temporal average.
    bool estimate_valid = finite3(irradiance) && (hits > 0 || any(greaterThan(rho, vec3(1e-5))));
    out_irradiance = vec4(estimate_valid ? irradiance : vec3(0), estimate_valid ? 1.0 : 0.0);
    int dominant = 1; for (int i = 2; i < 9; ++i) if (outcomes[i] > outcomes[dominant]) dominant = i;
    out_metadata = vec4(float(selection + 1), float(hits) / float(count),
        float(steps) / (float(count) * gi.trace_settings.y), float(dominant));
    out_unknown = vec4(outcomes[EXIT_SCREEN], outcomes[NEAR_PLANE] + outcomes[INVALID_RAY],
        outcomes[DISTANCE_LIMIT] + outcomes[EMPTY_SCREEN], outcomes[STEP_LIMIT] + outcomes[BACKFACE]) / float(count);
}
#endif
#else
bool receiver_at(ivec2 half_pixel, out ivec2 top, out vec3 position, out vec3 normal, out vec4 identity)
{
    top = ivec2(0); position = normal = vec3(0); identity = vec4(0);
    if (any(lessThan(half_pixel, ivec2(0))) || any(greaterThanEqual(half_pixel, ivec2(gi.extent.zw)))) return false;
    int selection = int(texelFetch(receiver_metadata, radiance_pixel(half_pixel, ivec2(gi.extent.zw)), 0).r + 0.5) - 1;
    if (selection < 0 || selection > 3) return false;
    top = half_pixel * 2 + ivec2(selection & 1, selection >> 1);
    return surface(top, position, normal, identity);
}

void main()
{
    out_irradiance = vec4(0);
    int mode = int(gi.filter_settings.x);
    bool resolve = mode == 2;
    ivec2 pixel = fragment_top(resolve ? ivec2(gi.extent.xy) : ivec2(gi.extent.zw));
    ivec2 top; vec3 position, normal; vec4 identity;
    bool valid = resolve ? surface(pixel, position, normal, identity)
        : receiver_at(pixel, top, position, normal, identity);
    if (!valid) return;
    if (resolve) top = pixel;
    ivec2 center = resolve ? pixel / 2 : pixel;
    // Probe noise spans a 16-pixel tile; reconstruct it at that footprint.
    int stride = !resolve && int(texelFetch(receiver_metadata, radiance_pixel(center, ivec2(gi.extent.zw)), 0).a + 0.5) == 9 ? 4 : 1;
    vec3 sum = vec3(0); float valid_weight = 0.0, geometry_weight = 0.0;
    for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x)
    {
        if ((resolve && (abs(x) > 1 || abs(y) > 1)) || (!resolve && ((mode == 0 && y != 0) || (mode == 1 && x != 0)))) continue;
        ivec2 neighbor = center + ivec2(x, y) * stride, other_top;
        vec3 other_position, other_normal; vec4 other_identity;
        if (!receiver_at(neighbor, other_top, other_position, other_normal, other_identity) || any(notEqual(identity, other_identity))) continue;
        float agreement = dot(normal, other_normal);
        if (agreement < 0.9) continue;
        float depth_delta = abs(other_position.z - position.z);
        float depth_scale = max(0.02, -position.z * 0.01) * float(stride);
        float plane = abs(dot(other_position - position, normal));
        float plane_scale = min(0.15, max(0.02, -position.z * 0.005));
        if (depth_delta > depth_scale * 3.0 || plane > plane_scale * 3.0) continue;
        vec2 distance = vec2(other_top - top) * (0.5 / float(stride));
        float weight = exp(-dot(distance, distance) / 4.5 - depth_delta / depth_scale - plane / plane_scale) * pow(max(agreement, 0.0), 32.0);
        vec4 value = texelFetch(source_irradiance, radiance_pixel(neighbor, ivec2(gi.extent.zw)), 0);
        geometry_weight += weight;
        valid_weight += weight * value.a;
        sum += value.rgb * (weight * value.a);
    }
    if (valid_weight > 1e-6)
        out_irradiance = vec4(min(max(sum / valid_weight, vec3(0)), vec3(65504)), clamp(valid_weight / max(geometry_weight, 1e-6), 0.0, 1.0));
}
#endif
