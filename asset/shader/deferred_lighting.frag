#version 460

#if KP_RAY_QUERY
#extension GL_EXT_ray_query : require
layout(binding = 14) uniform accelerationStructureEXT scene_tlas;
#endif

const float PI = 3.14159265359;
const uint LIGHT_ABI_VERSION = 2u;
const uint LIGHT_TYPE_DIRECTIONAL = 0u;
const uint LIGHT_TYPE_POINT = 1u;
const uint LIGHT_TYPE_SPOT = 2u;
const uint SHADOW_KIND_DIRECTIONAL_2D = 1u;
const uint SHADOW_KIND_SPOT_2D = 2u;
const uint SHADOW_KIND_POINT_CUBE = 3u;
const uint DIRECTIONAL_SHADOW_BINDING_SLOT = 0u;
const uint SPOT_SHADOW_BINDING_SLOT = 1u;
const uint MAX_FRAME_LIGHTS = 1024u;

layout(binding = 0) uniform sampler2D gbuffer_albedo;
layout(binding = 1) uniform sampler2D gbuffer_normal;
layout(binding = 2) uniform sampler2D gbuffer_material;
layout(binding = 3) uniform sampler2D gbuffer_depth;
layout(binding = 15) uniform sampler2D screen_space_ao;
layout(binding = 6) uniform sampler2D directional_shadow_depth;
layout(binding = 11) uniform sampler2D spot_shadow_depth;
layout(binding = 12) uniform sampler2D point_shadow_depth;
layout(binding = 7) uniform sampler2D environment_radiance;
layout(binding = 8) uniform sampler2D environment_irradiance;
layout(binding = 9) uniform sampler2D environment_prefilter;
layout(binding = 10) uniform sampler2D environment_brdf_lut;

struct LightGpuData
{
    vec4 color_intensity;
    vec4 position_range;
    vec4 direction_inner_cone;
    float outer_cone_radians;
    uint type;
    uint shadow_kind;
    uint shadow_binding_slot;
    uint layer_mask;
    uint enabled;
    uint reserved0;
    uint reserved1;
    uint reserved2;
    uint reserved3;
    uint reserved4;
    uint reserved5;
};

layout(std430, binding = 4) readonly buffer FrameLighting
{
    uvec4 header;
    uvec4 cluster_grid;
    vec4 cluster_depth;
    mat4 cluster_view;
    mat4 cluster_view_projection;
    uvec4 cluster_offsets;
    LightGpuData lights[MAX_FRAME_LIGHTS];
    uint cluster_words[];
} frame_lighting;

layout(std140, binding = 5) uniform DeferredLightingConstants
{
    mat4 inverse_view_projection;
    vec4 camera_world_position;
    mat4 directional_shadow_view_projection;
    vec4 directional_shadow_params;
    mat4 spot_shadow_view_projection;
    vec4 spot_shadow_params;
    vec4 environment_ibl_params;
} lighting_constants;

layout(std140, binding = 13) uniform PointShadowConstants
{
    mat4 point_face_view_projection[6];
    vec4 point_shadow_params;
} point_shadow_constants;

layout(location = 0) in vec2 frag_texcoord;
layout(location = 0) out vec4 out_color;
layout(binding = 16) uniform sampler2D gbuffer_emissive;
#if KP_AREA_SHADOW
layout(binding=17) uniform sampler2D area_visibility;
layout(binding=18) uniform sampler2D area_guide;
layout(binding=19) uniform sampler2D gbuffer_identity;
#endif
#if KP_GI_INPUTS
layout(location = 1) out vec4 out_diffuse_source;
layout(location = 2) out vec4 out_diffuse_fallback;
#endif

vec3 reconstruct_world_at(vec2 uv, float depth)
{
    float ndc_z = depth * 2.0 - 1.0;
    vec2 ndc_xy = uv * 2.0 - 1.0;
#if KP_GRAPHICS_API_VULKAN
    ndc_xy.y = -ndc_xy.y;
#endif
    vec4 world = lighting_constants.inverse_view_projection *
                 vec4(ndc_xy, ndc_z, 1.0);
    return world.xyz / max(abs(world.w), 1e-7) * sign(world.w);
}

vec3 reconstruct_world_position(float depth) { return reconstruct_world_at(frag_texcoord, depth); }

#if KP_AREA_SHADOW
vec3 area_decode_normal(vec2 uv)
{
    vec2 f=uv*2-1;vec3 n=vec3(f,1-abs(f.x)-abs(f.y));
    if(n.z<0)n.xy=(1-abs(n.yx))*vec2(n.x>=0?1:-1,n.y>=0?1:-1);
    return normalize(n);
}
float reconstructed_area_visibility(vec3 world, vec3 normal)
{
    ivec2 extent=textureSize(gbuffer_depth,0),half_extent=textureSize(area_visibility,0);
    ivec2 pixel=clamp(ivec2(frag_texcoord*vec2(extent)),ivec2(0),extent-1);
    vec4 identity=texelFetch(gbuffer_identity,pixel,0);
    vec2 grid=frag_texcoord*vec2(extent)*.5-.5;ivec2 base=ivec2(floor(grid));vec2 f=fract(grid);
    float sum=0,weight=0,distance=length(world-lighting_constants.camera_world_position.xyz);
    for(int y=0;y<2;++y)for(int x=0;x<2;++x)
    {
        ivec2 at=base+ivec2(x,y);
        if(any(lessThan(at,ivec2(0)))||any(greaterThanEqual(at,half_extent)))continue;
        ivec2 hp=ivec2(at.x,half_extent.y-1-at.y);
        vec4 guide=texelFetch(area_guide,hp,0),value=texelFetch(area_visibility,hp,0);
        int selection=int(guide.w+.5)-1;if(value.a<.5||selection<0||selection>3)continue;
        ivec2 full=at*2+ivec2(selection&1,selection>>1);
        if(any(greaterThanEqual(full,extent))||any(notEqual(identity,texelFetch(gbuffer_identity,full,0))))continue;
        if(dot(normal,area_decode_normal(guide.xy))<.95)continue;
        vec3 p=reconstruct_world_at((vec2(full)+.5)/vec2(extent),texelFetch(gbuffer_depth,full,0).r);
        if(abs(dot(p-world,normal))>max(.02,distance*.005)||length(p-world)>max(.05,distance*.04))continue;
        float w=(x==0?1-f.x:f.x)*(y==0?1-f.y:f.y);sum+=value.r*w;weight+=w;
    }
    return weight>1e-6?clamp(sum/weight,0,1):-1;
}
#endif

vec2 environment_uv(vec3 direction)
{
    direction = normalize(direction);
    return vec2(atan(direction.z, direction.x) / (2.0 * PI) + 0.5,
                asin(clamp(direction.y, -1.0, 1.0)) / PI + 0.5);
}

vec3 sample_environment_background()
{
    vec3 world_far = reconstruct_world_position(1.0);
    vec3 direction = normalize(world_far - lighting_constants.camera_world_position.xyz);
    return max(texture(environment_radiance, environment_uv(direction)).rgb, vec3(0.0));
}

vec3 fresnel_schlick_roughness(float cosine, vec3 reflectance_at_normal,
                               float roughness)
{
    return reflectance_at_normal +
           (max(vec3(1.0 - roughness), reflectance_at_normal) - reflectance_at_normal) *
               pow(clamp(1.0 - cosine, 0.0, 1.0), 5.0);
}

vec3 sample_prefiltered_environment(vec3 direction, float roughness)
{
    float level_count = max(lighting_constants.environment_ibl_params.y, 2.0);
    float level = clamp(roughness, 0.0, 1.0) * (level_count - 1.0);
    float lower_level = floor(level);
    float upper_level = min(lower_level + 1.0, level_count - 1.0);
    vec2 uv = environment_uv(direction);
    float atlas_height = float(textureSize(environment_prefilter, 0).y);
    float band_height = atlas_height / level_count;
    float half_texel = 0.5 / max(band_height, 1.0);
    float band_v = clamp(uv.y, half_texel, 1.0 - half_texel);
    vec3 lower = texture(environment_prefilter,
                         vec2(uv.x, (lower_level + band_v) / level_count)).rgb;
    vec3 upper = texture(environment_prefilter,
                         vec2(uv.x, (upper_level + band_v) / level_count)).rgb;
    return max(mix(lower, upper, level - lower_level), vec3(0.0));
}

float distribution_ggx(vec3 normal, vec3 halfway, float roughness)
{
    float alpha = roughness * roughness;
    float alpha_squared = alpha * alpha;
    float n_dot_h = max(dot(normal, halfway), 0.0);
    float denominator = n_dot_h * n_dot_h * (alpha_squared - 1.0) + 1.0;
    return alpha_squared / max(PI * denominator * denominator, 1e-7);
}

float geometry_schlick_ggx(float n_dot_direction, float roughness)
{
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return n_dot_direction / max(n_dot_direction * (1.0 - k) + k, 1e-7);
}

float geometry_smith(vec3 normal, vec3 view_direction, vec3 light_direction,
                     float roughness)
{
    return geometry_schlick_ggx(max(dot(normal, view_direction), 0.0), roughness) *
           geometry_schlick_ggx(max(dot(normal, light_direction), 0.0), roughness);
}

vec3 fresnel_schlick(float cosine, vec3 reflectance_at_normal)
{
    return reflectance_at_normal + (1.0 - reflectance_at_normal) *
           pow(clamp(1.0 - cosine, 0.0, 1.0), 5.0);
}

float directional_shadow_visibility(vec3 world_position, vec3 normal,
                                    vec3 light_direction)
{
    vec4 light_clip = lighting_constants.directional_shadow_view_projection *
                      vec4(world_position, 1.0);
    if (abs(light_clip.w) <= 1e-7)
    {
        return 1.0;
    }
    vec3 light_ndc = light_clip.xyz / light_clip.w;
    vec2 shadow_uv = light_ndc.xy * 0.5 + 0.5;
#if KP_GRAPHICS_API_VULKAN
    shadow_uv.y = 1.0 - shadow_uv.y;
#endif
    float receiver_depth = light_ndc.z * 0.5 + 0.5;
    if (any(lessThan(shadow_uv, vec2(0.0))) ||
        any(greaterThan(shadow_uv, vec2(1.0))) ||
        receiver_depth < 0.0 || receiver_depth > 1.0)
    {
        return 1.0;
    }

    float bias = max(lighting_constants.directional_shadow_params.x,
                     lighting_constants.directional_shadow_params.y *
                         (1.0 - max(dot(normal, light_direction), 0.0)));
    float texel_size = lighting_constants.directional_shadow_params.z;
    float occluded_samples = 0.0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            float stored_depth = texture(
                directional_shadow_depth,
                shadow_uv + vec2(float(x), float(y)) * texel_size).r;
            occluded_samples += receiver_depth - bias > stored_depth ? 1.0 : 0.0;
        }
    }
    return 1.0 - occluded_samples / 9.0;
}

#if KP_RAY_QUERY
float ray_query_directional_visibility(vec3 world_position, vec3 normal,
                                       vec3 light_direction)
{
    const float normal_bias = 0.001;
    const float ray_min = 0.001;
    const float ray_max = 1.0e27;
    rayQueryEXT query;
    rayQueryInitializeEXT(query, scene_tlas,
                          gl_RayFlagsTerminateOnFirstHitEXT |
                              gl_RayFlagsOpaqueEXT,
                          0xff, world_position + normal * normal_bias,
                          ray_min, light_direction, ray_max);
    while (rayQueryProceedEXT(query))
    {
    }
    return rayQueryGetIntersectionTypeEXT(query, true) ==
                   gl_RayQueryCommittedIntersectionNoneEXT
               ? 1.0
               : 0.0;
}

float ray_query_point_visibility(vec3 world_position, vec3 normal,
                                 vec3 light_position)
{
    const float normal_bias = 0.001;
    const float ray_min = 0.001;
    vec3 light_delta = light_position - world_position;
    float light_distance = length(light_delta);
    if (light_distance <= ray_min)
    {
        return 1.0;
    }
    rayQueryEXT query;
    rayQueryInitializeEXT(query, scene_tlas,
                          gl_RayFlagsTerminateOnFirstHitEXT |
                              gl_RayFlagsOpaqueEXT,
                          0xff, world_position + normal * normal_bias,
                          ray_min, light_delta / light_distance,
                          light_distance - ray_min);
    while (rayQueryProceedEXT(query))
    {
    }
    return rayQueryGetIntersectionTypeEXT(query, true) ==
                   gl_RayQueryCommittedIntersectionNoneEXT
               ? 1.0
               : 0.0;
}
#endif

float spot_shadow_visibility(vec3 world_position, vec3 normal,
                             vec3 light_direction)
{
    vec4 light_clip = lighting_constants.spot_shadow_view_projection *
                      vec4(world_position, 1.0);
    if (abs(light_clip.w) <= 1e-7)
    {
        return 1.0;
    }
    vec3 light_ndc = light_clip.xyz / light_clip.w;
    vec2 shadow_uv = light_ndc.xy * 0.5 + 0.5;
#if KP_GRAPHICS_API_VULKAN
    shadow_uv.y = 1.0 - shadow_uv.y;
#endif
    float receiver_depth = light_ndc.z * 0.5 + 0.5;
    if (any(lessThan(shadow_uv, vec2(0.0))) ||
        any(greaterThan(shadow_uv, vec2(1.0))) ||
        receiver_depth < 0.0 || receiver_depth > 1.0)
    {
        return 1.0;
    }
    float bias = max(lighting_constants.spot_shadow_params.x,
                     lighting_constants.spot_shadow_params.y *
                         (1.0 - max(dot(normal, light_direction), 0.0)));
    float texel_size = lighting_constants.spot_shadow_params.z;
    float occluded_samples = 0.0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            float stored_depth = texture(
                spot_shadow_depth,
                shadow_uv + vec2(float(x), float(y)) * texel_size).r;
            occluded_samples += receiver_depth - bias > stored_depth ? 1.0 : 0.0;
        }
    }
    return 1.0 - occluded_samples / 9.0;
}

float point_shadow_visibility(vec3 world_position, vec3 normal,
                              vec3 light_position)
{
    float face_x = abs(world_position.x - light_position.x);
    float face_y = abs(world_position.y - light_position.y);
    float face_z = abs(world_position.z - light_position.z);
    int face = face_x >= face_y && face_x >= face_z
                   ? (world_position.x >= light_position.x ? 0 : 1)
                   : (face_y >= face_z
                          ? (world_position.y >= light_position.y ? 2 : 3)
                          : (world_position.z >= light_position.z ? 4 : 5));
    vec4 light_clip = point_shadow_constants.point_face_view_projection[face] *
                      vec4(world_position, 1.0);
    if (abs(light_clip.w) <= 1e-7)
    {
        return 1.0;
    }
    vec3 light_ndc = light_clip.xyz / light_clip.w;
    vec2 local_uv = light_ndc.xy * 0.5 + 0.5;
#if KP_GRAPHICS_API_VULKAN
    local_uv.y = 1.0 - local_uv.y;
#endif
    float receiver_depth = light_ndc.z * 0.5 + 0.5;
    if (any(lessThan(local_uv, vec2(0.0))) || any(greaterThan(local_uv, vec2(1.0))) ||
        receiver_depth < 0.0 || receiver_depth > 1.0 ||
        point_shadow_constants.point_shadow_params.y <= 0.0)
    {
        return 1.0;
    }
    const vec2 tile_scale = vec2(1.0 / 3.0, 1.0 / 2.0);
    const vec2 tile_origin[6] = vec2[6](
        vec2(0.0, 0.0), vec2(1.0, 0.0), vec2(2.0, 0.0),
        vec2(0.0, 1.0), vec2(1.0, 1.0), vec2(2.0, 1.0));
    vec2 shadow_uv = tile_origin[face] * tile_scale + local_uv * tile_scale;
    vec2 texel_size = vec2(point_shadow_constants.point_shadow_params.x,
                           point_shadow_constants.point_shadow_params.y);
    vec2 tile_min = tile_origin[face] * tile_scale + 0.5 * texel_size;
    vec2 tile_max = (tile_origin[face] + vec2(1.0)) * tile_scale - 0.5 * texel_size;
    float bias = max(point_shadow_constants.point_shadow_params.z,
                     point_shadow_constants.point_shadow_params.w *
                         (1.0 - max(dot(normal, normalize(light_position - world_position)), 0.0)));
    float occluded_samples = 0.0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            vec2 tap_uv = clamp(shadow_uv + vec2(float(x), float(y)) * texel_size,
                                tile_min, tile_max);
            float stored_depth = texture(point_shadow_depth, tap_uv).r;
            occluded_samples += receiver_depth - bias > stored_depth ? 1.0 : 0.0;
        }
    }
    return 1.0 - occluded_samples / 9.0;
}

float point_range_attenuation(float distance_to_light, float range)
{
    float range_ratio = distance_to_light / max(range, 1e-4);
    float cutoff = max(1.0 - range_ratio * range_ratio * range_ratio * range_ratio, 0.0);
    return cutoff / max(distance_to_light * distance_to_light, 1e-4);
}

float spot_cone_attenuation(vec3 spot_direction, vec3 surface_to_light,
                            float inner_cone_radians, float outer_cone_radians)
{
    float cosine_inner = cos(inner_cone_radians);
    float cosine_outer = cos(outer_cone_radians);
    float scale = 1.0 / max(cosine_inner - cosine_outer, 1e-4);
    float cosine_angle = dot(normalize(spot_direction), -surface_to_light);
    float attenuation = clamp(cosine_angle * scale - cosine_outer * scale, 0.0, 1.0);
    return attenuation * attenuation;
}

bool find_cluster_list(vec3 world_position, out uint offset, out uint count, out uint cluster)
{
    cluster = 0xffffffffu;
    if (frame_lighting.header.w == 0u) return false;
    vec4 world = vec4(world_position, 1.0);
    float depth = -(frame_lighting.cluster_view * world).z;
    vec4 clip = frame_lighting.cluster_view_projection * world;
    vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
    vec4 domain = frame_lighting.cluster_depth;
    if (clip.w <= 0.0 || depth < domain.x || depth >= domain.y ||
        any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0)))) return false;
    float t = domain.w > 0.5 ? (depth - domain.x) / (domain.y - domain.x)
        : log(depth / domain.x) * domain.z;
    uvec3 grid = frame_lighting.cluster_grid.xyz;
    uvec3 cell = min(uvec3(vec3(uv, max(t, 0.0)) * vec3(grid)), grid - 1u);
    cluster = (cell.z * grid.y + cell.y) * grid.x + cell.x;
    uint header_word = frame_lighting.cluster_offsets.y + cluster * 2u;
    offset = frame_lighting.cluster_words[header_word];
    count = frame_lighting.cluster_words[header_word + 1u];
    return count != 0xffffffffu;
}

#if KP_MANY_LIGHTS
// v3 appends (raw count, primary) per cell, then (absolute offset, count) per slice.
bool dense_domain(uint cell, inout uint offset, inout uint count, out uint primary)
{
    if (cell == 0xffffffffu || frame_lighting.header.x != 3u) return false;
    uvec4 offsets = frame_lighting.cluster_offsets;
    uint metadata = offsets.x + 2u * cell;
    if (metadata + 1u >= offsets.w) return false;
    uint raw = frame_lighting.cluster_words[metadata];
    if (raw <= 32u) return false;
    primary = frame_lighting.cluster_words[metadata + 1u];
    if (primary >= frame_lighting.header.y) return false;
    if (count == 0xffffffffu)
    {
        uvec3 grid = frame_lighting.cluster_grid.xyz;
        uint plane = grid.x * grid.y;
        uint slice = offsets.x + 2u * (plane * grid.z + cell / plane);
        if (slice + 1u >= offsets.w) return false;
        offset = frame_lighting.cluster_words[slice];
        count = frame_lighting.cluster_words[slice + 1u];
    }
    return count >= raw && count <= frame_lighting.header.y &&
           offset < offsets.w && count <= offsets.w - offset;
}

float random_unit(inout uint state)
{
    state = state * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return float(((word >> 22u) ^ word) >> 9u) * (1.0 / 8388608.0);
}

float local_importance(uint index, vec3 position, vec3 normal)
{
    LightGpuData light = frame_lighting.lights[index];
    vec3 delta = light.position_range.xyz - position;
    float d2 = dot(delta, delta);
    float cosine = dot(normal, delta);
    float range = max(light.position_range.w, 1e-4);
    if (cosine <= 0.0 || d2 >= range * range) return 0.0;
    float inv_distance = inversesqrt(max(d2, 1e-8));
    float ratio2 = d2 / (range * range);
    float attenuation = max(1.0 - ratio2 * ratio2, 1e-6) / max(d2, 1e-4);
    if (light.type == LIGHT_TYPE_SPOT)
        attenuation *= spot_cone_attenuation(light.direction_inner_cone.xyz, delta * inv_distance,
                                              light.direction_inner_cone.w, light.outer_cone_radians);
    float power = dot(abs(light.color_intensity.rgb * light.color_intensity.a), vec3(.2126, .7152, .0722));
    return power * attenuation * (cosine * inv_distance);
}

// Enumerate the promoted prefix. A slice has no ranking, so stratify all 16 draws.
uint sample_local(uint offset, uint count, uint primary, bool ranked, vec3 position, vec3 normal,
                  uint parity, float rotation, inout uint jitter, inout uint rng, out float weight)
{
    const uint draws = 8u;
    uint prefix = ranked ? 8u : 0u;
    float stride = float(count - prefix) / float(2u * draws - prefix);
    uint winner = primary;
    float total = 0.0, retained = 0.0;
    for (uint draw = 0u; draw < draws; ++draw)
    {
        uint slot = 2u * draw + parity;
        uint candidate = slot;
        if (slot >= prefix)
        {
            float within = fract(random_unit(jitter) + rotation);
            candidate = min(prefix + uint((float(slot - prefix) + within) * stride), count - 1u);
        }
        uint i = frame_lighting.cluster_words[offset + candidate];
        float score = i == primary ? 0.0 : local_importance(i, position, normal);
        float proposal = slot < prefix ? score : score * stride;
        total += proposal;
        if (random_unit(rng) * total < proposal)
        {
            winner = i;
            retained = score;
        }
    }
    // The tail's inverse inclusion probability is already in total. Sum both reservoirs.
    weight = retained > 0.0 ? total / retained : 0.0;
    return winner;
}
#endif

vec3 direct_brdf(vec3 normal, vec3 view_direction, vec3 light_direction,
                 vec3 albedo, float metallic, float roughness, vec3 f0)
{
    vec3 halfway=normalize(view_direction+light_direction);
    float n_dot_l=max(dot(normal,light_direction),0.0);
    float ndf=distribution_ggx(normal,halfway,roughness);
    float geometry=geometry_smith(normal,view_direction,light_direction,roughness);
    vec3 fresnel=fresnel_schlick(max(dot(halfway,view_direction),0.0),f0);
    vec3 specular=ndf*geometry*fresnel/max(4.0*max(dot(normal,view_direction),0.0)*n_dot_l,1e-5);
    return (vec3(1)-fresnel)*(1-metallic)*albedo/PI+specular;
}

void main()
{
#if KP_GI_INPUTS
    out_diffuse_source = vec4(0.0);
    out_diffuse_fallback = vec4(0.0);
#endif
    float depth = texture(gbuffer_depth, frag_texcoord).r;
    if (depth >= 0.999999)
    {
#if KP_MANY_LIGHTS
        if (lighting_constants.directional_shadow_params.w < 0.0)
        {
            out_color = vec4(0, 0, 0, 1);
            return;
        }
#endif
#if KP_RAY_QUERY
        // Keep the RT validation image focused on geometry and direct lighting.
        out_color = vec4(0.0, 0.0, 0.0, 1.0);
#else
        out_color = vec4(sample_environment_background(), 1.0);
#endif
        return;
    }

    vec3 albedo = max(texture(gbuffer_albedo, frag_texcoord).rgb, vec3(0.0));
    vec3 normal_sample = texture(gbuffer_normal, frag_texcoord).xyz;
    vec3 normal = dot(normal_sample, normal_sample) > 1e-8
                      ? normalize(normal_sample)
                      : vec3(0.0, 0.0, 1.0);
    vec3 material = texture(gbuffer_material, frag_texcoord).rgb;
    float metallic = clamp(material.r, 0.0, 1.0);
    float roughness = clamp(material.g, 0.045, 1.0);
    float occlusion = clamp(material.b, 0.0, 1.0);
    vec3 world_position = reconstruct_world_position(depth);
    vec3 view_delta = lighting_constants.camera_world_position.xyz - world_position;
    vec3 view_direction = dot(view_delta, view_delta) > 1e-8
                              ? normalize(view_delta)
                              : normal;
    vec3 f0 = mix(vec3(0.04), albedo, metallic);
    vec3 direct = vec3(0.0);

    uint light_count = min(frame_lighting.header.y, MAX_FRAME_LIGHTS);
    uint list_offset, list_count, cell;
    bool clustered = find_cluster_list(world_position, list_offset, list_count, cell);
#if KP_MANY_LIGHTS
    float phase = lighting_constants.directional_shadow_params.w;
    uint primary;
    bool dense = dense_domain(cell, list_offset, list_count, primary);
    if (phase < 0.0)
    {
        vec3 color = dense ? (clustered ? vec3(0,0,1) : vec3(0,1,1))
                           : (clustered || frame_lighting.header.w == 0u ? vec3(0,1,0) : vec3(1,0,0));
        out_color = vec4(color, 1);
        return;
    }
    uvec3 selected;
    vec3 weights;
    if (dense)
    {
        uint jitter = uint(gl_FragCoord.x) + (uint(gl_FragCoord.y) << 16u);
        uint rng = jitter ^ ((uint(phase) + 1u) * 0x9e3779b9u);
        float rotation = float(bitfieldReverse(uint(phase)) >> 9u) * (1.0 / 8388608.0);
        selected.x = primary;
        weights.x = 1.0;
        selected.y = sample_local(list_offset, list_count, primary, clustered, world_position, normal,
                                  0u, rotation, jitter, rng, weights.y);
        selected.z = sample_local(list_offset, list_count, primary, clustered, world_position, normal,
                                  1u, rotation, jitter, rng, weights.z);
        clustered = true;
        list_count = 3u;
    }
#else
    if (frame_lighting.header.x != LIGHT_ABI_VERSION) light_count = 0u;
#endif
    uint global_count = clustered ? frame_lighting.cluster_grid.w : 0u;
    uint iterations = clustered ? global_count + list_count : light_count;
    for (uint candidate = 0u; candidate < iterations; ++candidate)
    {
        uint index;
#if KP_MANY_LIGHTS
        float sample_weight = 1.0;
        if (dense && candidate >= global_count)
        {
            sample_weight = weights[candidate - global_count];
            if (sample_weight == 0.0) continue;
            index = selected[candidate - global_count];
        }
        else
#endif
        index = clustered ? (candidate < global_count
            ? frame_lighting.cluster_words[candidate]
            : frame_lighting.cluster_words[list_offset + candidate - global_count]) : candidate;
        LightGpuData light = frame_lighting.lights[index];
        if (light.enabled == 0u)
        {
            continue;
        }

#if KP_RAY_QUERY
        if(light.type==LIGHT_TYPE_POINT && light.direction_inner_cone.w>0.5)
        {
            vec3 u=uintBitsToFloat(uvec3(light.reserved0,light.reserved1,light.reserved2));
            vec3 v=uintBitsToFloat(uvec3(light.reserved3,light.reserved4,light.reserved5));
            float area=4.0*length(cross(u,v));
            if(area<=1e-8)continue;
            // Fixed area quadrature avoids adding frame noise to direct shadows.
#if KP_AREA_SHADOW
            float reconstructed=roughness>=.7&&metallic<=.01 ? reconstructed_area_visibility(world_position,normal) : -1;
#endif
            for(int y=0;y<8;++y)for(int x=0;x<8;++x)
            {
                vec2 square=2.0*(vec2(x,y)+0.5)/8.0-1.0;
                vec3 emitter=light.position_range.xyz+square.x*u+square.y*v;
                vec3 delta=emitter-world_position;float d2=dot(delta,delta),distance=sqrt(d2);
                if(distance<=1e-4||distance>=light.position_range.w)continue;
                vec3 direction=delta/distance;
                float cosine=max(dot(normal,direction),0.0);
                float emitter_cosine=max(dot(light.direction_inner_cone.xyz,-direction),0.0);
                if(cosine<=0.0||emitter_cosine<=0.0)continue;
                float visibility=1.0;
                if(light.outer_cone_radians>0.5)
                {
#if KP_AREA_SHADOW
                    visibility=reconstructed>=0?reconstructed:ray_query_point_visibility(world_position,normal,emitter);
#else
                    visibility=ray_query_point_visibility(world_position,normal,emitter);
#endif
                }
                vec3 incident=light.color_intensity.rgb*light.color_intensity.a*(area/64.0)*emitter_cosine/d2;
                direct+=direct_brdf(normal,view_direction,direction,albedo,metallic,roughness,f0)*incident*cosine*visibility;
#if KP_GI_INPUTS
                out_diffuse_source.rgb+=(vec3(1)-f0)*(1-metallic)*albedo/PI*incident*cosine*visibility;
#endif
            }
            continue;
        }
#endif
        vec3 light_direction;
        float attenuation = 1.0;
        bool directional = light.type == LIGHT_TYPE_DIRECTIONAL;
        if (directional)
        {
            // Authored direction is the direction the light travels; surface-to-light
            // is its negation.
            light_direction = normalize(-light.direction_inner_cone.xyz);
        }
        else if (light.type == LIGHT_TYPE_POINT)
        {
            vec3 light_delta = light.position_range.xyz - world_position;
            float distance_to_light = length(light_delta);
            if (distance_to_light >= light.position_range.w)
            {
                continue;
            }
            light_direction = light_delta / max(distance_to_light, 1e-4);
            attenuation = point_range_attenuation(distance_to_light, light.position_range.w);
            // The rectangle's center approximation still emits only forward.
            if (light.direction_inner_cone.w > 0.5)
                attenuation *= max(dot(light.direction_inner_cone.xyz, -light_direction), 0.0);
        }
        else if (light.type == LIGHT_TYPE_SPOT)
        {
            vec3 light_delta = light.position_range.xyz - world_position;
            float distance_to_light = length(light_delta);
            if (distance_to_light >= light.position_range.w)
            {
                continue;
            }
            light_direction = light_delta / max(distance_to_light, 1e-4);
            attenuation = point_range_attenuation(distance_to_light, light.position_range.w) *
                          spot_cone_attenuation(light.direction_inner_cone.xyz, light_direction,
                                                light.direction_inner_cone.w,
                                                light.outer_cone_radians);
        }
        else
        {
            continue;
        }
        float n_dot_l = max(dot(normal, light_direction), 0.0);
        if (n_dot_l <= 0.0)
        {
            continue;
        }

        vec3 brdf=direct_brdf(normal,view_direction,light_direction,albedo,metallic,roughness,f0);
        vec3 radiance = light.color_intensity.rgb * light.color_intensity.a * attenuation;
#if KP_MANY_LIGHTS
        radiance *= sample_weight;
#endif
        float shadow_visibility = 1.0;
#if KP_RAY_QUERY
        if (directional)
        {
            shadow_visibility = ray_query_directional_visibility(
                world_position, normal, light_direction);
        }
        else if (light.type == LIGHT_TYPE_POINT)
        {
            shadow_visibility = ray_query_point_visibility(
                world_position, normal, light.position_range.xyz);
        }
#else
        if (directional && light.shadow_kind == SHADOW_KIND_DIRECTIONAL_2D &&
            light.shadow_binding_slot == DIRECTIONAL_SHADOW_BINDING_SLOT)
        {
            shadow_visibility = directional_shadow_visibility(
                world_position, normal, light_direction);
        }
#endif
        else if (!directional && light.type == LIGHT_TYPE_SPOT &&
                 light.shadow_kind == SHADOW_KIND_SPOT_2D &&
                 light.shadow_binding_slot == SPOT_SHADOW_BINDING_SLOT)
        {
            shadow_visibility = spot_shadow_visibility(
                world_position, normal, light_direction);
        }
        else if (light.type == LIGHT_TYPE_POINT &&
                 light.shadow_kind == SHADOW_KIND_POINT_CUBE &&
                 light.shadow_binding_slot == 2u)
        {
            shadow_visibility = point_shadow_visibility(
                world_position, normal, light.position_range.xyz);
        }
#if KP_GI_INPUTS
        out_diffuse_source.rgb += (vec3(1.0) - f0) * (1.0 - metallic) * albedo / PI *
                                  radiance * n_dot_l * shadow_visibility;
#endif
        direct += brdf * radiance * n_dot_l *
                  shadow_visibility;
    }

    vec3 ambient;
    vec3 diffuse_fallback = vec3(0.0);
    if (lighting_constants.environment_ibl_params.x > 0.5)
    {
        float n_dot_v = max(dot(normal, view_direction), 0.0);
        vec3 fresnel = fresnel_schlick_roughness(n_dot_v, f0, roughness);
        vec3 diffuse_weight = (vec3(1.0) - fresnel) * (1.0 - metallic);
        vec3 irradiance = max(texture(environment_irradiance,
                                      environment_uv(normal)).rgb,
                              vec3(0.0));
        vec3 reflected = reflect(-view_direction, normal);
        vec3 prefiltered = sample_prefiltered_environment(reflected, roughness);
        vec2 brdf = texture(environment_brdf_lut,
                            vec2(n_dot_v, roughness)).rg;
        vec3 diffuse = irradiance * albedo / PI;
        vec3 specular = prefiltered * (fresnel * brdf.x + brdf.y);
        float screen_occlusion = lighting_constants.environment_ibl_params.w > 0.5
            ? texture(screen_space_ao, frag_texcoord).r : 1.0;
        float diffuse_occlusion = min(occlusion, screen_occlusion);
        diffuse_fallback = diffuse_weight * diffuse * diffuse_occlusion * lighting_constants.environment_ibl_params.z;
        ambient = (diffuse_weight * diffuse * diffuse_occlusion + specular * occlusion) *
                  lighting_constants.environment_ibl_params.z;
    }
    else
    {
        float screen_occlusion = lighting_constants.environment_ibl_params.w > 0.5
            ? texture(screen_space_ao, frag_texcoord).r : 1.0;
        ambient = 0.02 * albedo * min(occlusion, screen_occlusion);
        diffuse_fallback = ambient;
    }
    vec3 emitted = max(texture(gbuffer_emissive, frag_texcoord).rgb, vec3(0.0));
    out_color = vec4(ambient + direct + emitted, 1.0);
#if KP_GI_INPUTS
    out_diffuse_source = vec4(out_diffuse_source.rgb + emitted, 1.0);
    out_diffuse_fallback = vec4(diffuse_fallback, 1.0);
#endif
}
