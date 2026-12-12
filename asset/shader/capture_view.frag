#version 450

const uint CAPTURE_LINEAR_DEPTH = 1u;
const uint CAPTURE_WORLD_NORMAL = 2u;
const uint CAPTURE_BASE_COLOR = 3u;
const uint CAPTURE_MATERIAL_PARAMS = 4u;
const uint CAPTURE_SHADOW_VISIBILITY = 5u;
const uint CAPTURE_SPOT_SHADOW_DEPTH = 6u;
const uint CAPTURE_SPOT_SHADOW_VISIBILITY = 7u;
const uint CAPTURE_POINT_SHADOW_DEPTH = 8u;
const uint CAPTURE_POINT_SHADOW_VISIBILITY = 9u;
const uint CAPTURE_SELECTION_MASK = 10u;
const uint CAPTURE_SCREEN_SPACE_AO_RAW = 11u;
const uint CAPTURE_SCREEN_SPACE_AO_FILTERED = 12u;
const uint CAPTURE_MOTION_VECTORS = 13u;
const uint CAPTURE_FOG_TRANSMITTANCE = 16u;

layout(binding = 2) uniform sampler2D gbuffer_albedo;
layout(binding = 3) uniform sampler2D gbuffer_normal;
layout(binding = 4) uniform sampler2D gbuffer_material;
layout(binding = 5) uniform sampler2D gbuffer_depth;
layout(binding = 6) uniform sampler2D directional_shadow_depth;
layout(binding = 8) uniform sampler2D spot_shadow_depth;
layout(binding = 9) uniform sampler2D point_shadow_depth;
layout(binding = 11) uniform sampler2D selection_mask;
layout(binding = 12) uniform sampler2D diagnostic_texture;
layout(binding = 13) uniform sampler2D gbuffer_motion;

layout(std140, binding = 7) uniform CaptureViewConstants
{
    mat4 inverse_view_projection;
    mat4 view;
    mat4 directional_shadow_view_projection;
    vec4 directional_shadow_params;
    mat4 spot_shadow_view_projection;
    vec4 spot_shadow_params;
    vec4 light_direction_and_view;
    vec4 depth_params;
    vec4 punctual_depth_params;
    vec4 diagnostic_params,world_volume;
} capture_constants;

layout(std140, binding = 10) uniform PointShadowConstants
{
    mat4 point_face_view_projection[6];
    vec4 point_shadow_params;
} point_shadow_constants;

layout(location = 0) in vec2 frag_texcoord;
layout(location = 0) out vec4 out_color;

vec3 reconstruct_world_position(vec2 source_uv, float depth)
{
    float ndc_z = depth * 2.0 - 1.0;
    vec2 ndc_xy = source_uv * 2.0 - 1.0;
#if KP_GRAPHICS_API_VULKAN
    ndc_xy.y = -ndc_xy.y;
#endif
    vec4 world = capture_constants.inverse_view_projection *
                 vec4(ndc_xy, ndc_z, 1.0);
    return world.xyz / max(abs(world.w), 1e-7) * sign(world.w);
}

float shadow_visibility(vec3 world_position, vec3 normal)
{
    if (capture_constants.depth_params.y < 0.5)
    {
        return 1.0;
    }
    vec4 light_clip = capture_constants.directional_shadow_view_projection *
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

    vec3 light_direction = normalize(capture_constants.light_direction_and_view.xyz);
    float bias = max(capture_constants.directional_shadow_params.x,
                     capture_constants.directional_shadow_params.y *
                         (1.0 - max(dot(normal, light_direction), 0.0)));
    float texel_size = capture_constants.directional_shadow_params.z;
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

float spot_shadow_visibility(vec3 world_position, vec3 normal)
{
    if (capture_constants.depth_params.z < 0.5)
    {
        return 1.0;
    }
    vec4 light_clip = capture_constants.spot_shadow_view_projection *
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
    float bias = max(capture_constants.spot_shadow_params.x,
                     capture_constants.spot_shadow_params.y *
                         (1.0 - max(dot(normal, -normalize(capture_constants.light_direction_and_view.xyz)), 0.0)));
    float texel_size = capture_constants.spot_shadow_params.z;
    float occluded_samples = 0.0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            float stored_depth = texture(spot_shadow_depth,
                shadow_uv + vec2(float(x), float(y)) * texel_size).r;
            occluded_samples += receiver_depth - bias > stored_depth ? 1.0 : 0.0;
        }
    }
    return 1.0 - occluded_samples / 9.0;
}

float point_shadow_visibility(vec3 world_position, vec3 normal, vec3 light_position)
{
    if (capture_constants.depth_params.w < 0.5) return 1.0;
    vec3 delta = world_position - light_position;
    float ax = abs(delta.x), ay = abs(delta.y), az = abs(delta.z);
    int face = ax >= ay && ax >= az ? (delta.x >= 0.0 ? 0 : 1)
             : (ay >= az ? (delta.y >= 0.0 ? 2 : 3) : (delta.z >= 0.0 ? 4 : 5));
    vec4 clip = point_shadow_constants.point_face_view_projection[face] * vec4(world_position, 1.0);
    if (abs(clip.w) <= 1e-7) return 1.0;
    vec3 ndc = clip.xyz / clip.w;
    vec2 local_uv = ndc.xy * 0.5 + 0.5;
#if KP_GRAPHICS_API_VULKAN
    local_uv.y = 1.0 - local_uv.y;
#endif
    float receiver_depth = ndc.z * 0.5 + 0.5;
    if (any(lessThan(local_uv, vec2(0.0))) || any(greaterThan(local_uv, vec2(1.0))) ||
        receiver_depth < 0.0 || receiver_depth > 1.0) return 1.0;
    const vec2 scale = vec2(1.0 / 3.0, 1.0 / 2.0);
    const vec2 origins[6] = vec2[6](vec2(0,0), vec2(1,0), vec2(2,0),
                                    vec2(0,1), vec2(1,1), vec2(2,1));
    vec2 texel = vec2(point_shadow_constants.point_shadow_params.x,
                      point_shadow_constants.point_shadow_params.y);
    vec2 uv = origins[face] * scale + local_uv * scale;
    vec2 lo = origins[face] * scale + texel * 0.5;
    vec2 hi = (origins[face] + vec2(1.0)) * scale - texel * 0.5;
    float bias = max(point_shadow_constants.point_shadow_params.z,
                     point_shadow_constants.point_shadow_params.w *
                         (1.0 - max(dot(normal, normalize(light_position - world_position)), 0.0)));
    float occluded = 0.0;
    for (int y=-1; y<=1; ++y) for (int x=-1; x<=1; ++x)
        occluded += receiver_depth - bias > texture(point_shadow_depth,
            clamp(uv + vec2(x,y) * texel, lo, hi)).r ? 1.0 : 0.0;
    return 1.0 - occluded / 9.0;
}

float linearize_punctual_depth(float depth, float near_plane, float far_plane)
{
    // Shadow maps use the same perspective depth convention as the scene
    // projection. Mapping to linear [0, 1] makes the diagnostic useful even
    // when the receiver occupies only a small fraction of a large range.
    float ndc_z = depth * 2.0 - 1.0;
    float denominator = far_plane + near_plane - ndc_z * (far_plane - near_plane);
    return clamp((2.0 * near_plane) / max(denominator, 1e-6), 0.0, 1.0);
}

void main()
{
    uint view = uint(capture_constants.light_direction_and_view.w + 0.5);
    if(view>=42u&&view<=44u)
    {
        vec4 value=texture(diagnostic_texture,frag_texcoord);
        out_color=vec4(vec3(view==44u?value.b/16:value.r),1);
        return;
    }
    if(view>=37u&&view<=41u)
    {
        vec4 value=texture(diagnostic_texture,frag_texcoord);
        out_color=vec4(max(value.rgb,vec3(0))/(1+max(value.rgb,vec3(0))),1);
        if(view==38u)out_color=vec4(value.r/20,sqrt(max(0,value.g))/20,0,1);
        if(view==39u)out_color=vec4(vec3(value.a),1);
        if(view==41u)out_color=vec4(value.a<0?1:0,clamp(abs(value.a)/20,0,1),0,1);
        if(view==40u)
        {
            out_color=vec4(vec3(.04),1);
            float depth=texture(gbuffer_depth,frag_texcoord).r;
            vec3 position=reconstruct_world_position(frag_texcoord,depth);
            vec3 grid=(position-capture_constants.world_volume.xyz)/capture_constants.world_volume.w;
            ivec3 cell=ivec3(floor(grid));
            mat4 projection=inverse(capture_constants.inverse_view_projection);
            vec2 resolution=textureSize(gbuffer_depth,0);
            for(int z=0;z<2;++z)for(int y=0;y<2;++y)for(int x=0;x<2;++x)
            {
                ivec3 q=cell+ivec3(x,y,z);
                if(any(lessThan(q,ivec3(0)))||any(greaterThan(q,ivec3(31,11,31))))continue;
                vec4 clip=projection*vec4(capture_constants.world_volume.xyz+vec3(q)*capture_constants.world_volume.w,1);
                if(clip.w<=0)continue;
                vec3 ndc=clip.xyz/clip.w;vec2 uv=ndc.xy*.5+.5;
#if KP_GRAPHICS_API_VULKAN
                uv.y=1-uv.y;
#endif
                if(length((uv-frag_texcoord)*resolution)>3)continue;
                if(ndc.z>depth*2-1+.002)continue;
                int index=q.x+32*q.y+384*q.z;
                float valid=texelFetch(diagnostic_texture,ivec2(index%128,index/128)*8+ivec2(4),0).a;
                out_color=vec4(valid>.5?vec3(.1,1,.2):vec3(1,.2,.1),1);
            }
        }
        return;
    }
    if (view == CAPTURE_SPOT_SHADOW_DEPTH)
    {
        float depth = linearize_punctual_depth(
            texture(spot_shadow_depth, frag_texcoord).r,
            capture_constants.punctual_depth_params.x,
            capture_constants.punctual_depth_params.y);
        out_color = vec4(vec3(depth), 1.0);
        return;
    }
    if (view == CAPTURE_POINT_SHADOW_DEPTH)
    {
        float depth = linearize_punctual_depth(
            texture(point_shadow_depth, frag_texcoord).r,
            capture_constants.punctual_depth_params.z,
            capture_constants.punctual_depth_params.w);
        out_color = vec4(vec3(depth), 1.0);
        return;
    }
    vec2 source_uv = frag_texcoord;
#if KP_GRAPHICS_API_VULKAN
    // A single conversion pass must undo Vulkan's negative-height producer
    // orientation. Final SceneColor receives two fullscreen conversions and
    // therefore already cancels this flip.
    source_uv.y = 1.0 - source_uv.y;
#endif
    if (view == 45u)
    {
        const ivec2 extent = textureSize(gbuffer_motion, 0);
        const ivec2 guide = clamp(ivec2(source_uv * vec2(extent)), ivec2(0), extent - 1);
        // This diagnostic reuses the capture bindings for submitted TAA inputs.
        const vec4 identity = texelFetch(selection_mask, guide, 0);
        const uvec4 bytes = uvec4(round(identity * 255.0));
        const uint id = bytes.x | (bytes.y << 8u) | (bytes.z << 16u) | (bytes.w << 24u);
        if (id == 0u || id >= 16384u)
        {
            out_color = vec4(0.0);
            return;
        }
        const vec4 motion = texelFetch(gbuffer_motion, guide, 0);
        const vec2 previous_uv = frag_texcoord + vec2(motion.x, -motion.y);
        bool retained = motion.w > 0.5 && all(greaterThanEqual(previous_uv, vec2(0))) &&
                        all(lessThanEqual(previous_uv, vec2(1)));
        float delta = 0.0;
        if (retained)
        {
            const ivec2 prior = clamp(ivec2(previous_uv * vec2(extent)), ivec2(0), extent - 1);
            const vec4 previous_identity = texelFetch(diagnostic_texture, prior, 0);
            const vec4 metadata = texelFetch(directional_shadow_depth, prior, 0);
            const float packed_depth = round(metadata.z * 255.0) * 256.0 + round(metadata.w * 255.0);
            const float previous_depth = exp2(packed_depth / 65535.0 * log2(65505.0)) - 1.0;
            const float expected_depth = texelFetch(gbuffer_normal, guide, 0).w;
            retained = all(equal(identity, previous_identity)) && expected_depth > 0.0 &&
                       abs(previous_depth - expected_depth) <= max(0.02, expected_depth * 0.02);
            const vec3 current = max(texture(gbuffer_albedo, frag_texcoord).rgb, vec3(0));
            const vec3 previous = max(texture(gbuffer_material, previous_uv).rgb, vec3(0));
            const float a = dot(current, vec3(0.2126, 0.7152, 0.0722));
            const float b = dot(previous, vec3(0.2126, 0.7152, 0.0722));
            delta = a / (1.0 + a) - b / (1.0 + b);
        }
        const uint error = uint(round(clamp(delta * 0.5 + 0.5, 0.0, 1.0) * 65535.0));
        const uint status = retained ? 1u : 2u;
        const vec3 encoded = vec3(error & 255u, error >> 8u, id & 255u) / 255.0;
        // Preserve data bytes through CaptureOutput's sRGB attachment conversion.
        const vec3 linear = mix(encoded / 12.92, pow((encoded + 0.055) / 1.055, vec3(2.4)),
                                greaterThan(encoded, vec3(0.04045)));
        out_color = vec4(linear, float((status << 6u) | (id >> 8u)) / 255.0);
        return;
    }
    if (view == CAPTURE_SELECTION_MASK)
    {
        out_color = vec4(vec3(texture(selection_mask, source_uv).r), 1.0);
        return;
    }
    if (view == CAPTURE_SCREEN_SPACE_AO_RAW ||
        view == CAPTURE_SCREEN_SPACE_AO_FILTERED)
    {
        float ao = capture_constants.diagnostic_params.x > 0.5
                       ? texture(diagnostic_texture, source_uv).r
                       : 1.0;
        out_color = vec4(vec3(ao), 1.0);
        return;
    }
    if (view >= 33u && view <= 36u)
    {
        vec4 value=texture(diagnostic_texture,frag_texcoord);
        if(view==33u) out_color=vec4(value.r>.5?1:0,clamp(value.g/capture_constants.depth_params.x,0,1),value.r/256,1);
        else if(view==34u) out_color=vec4(max(value.rgb,vec3(0))/(vec3(1)+max(value.rgb,vec3(0))),1);
        else if(view==35u) out_color=vec4(value.z,value.x,value.w,1);
        else out_color=vec4(vec3(value.r),1);
        return;
    }
    if (view >= 29u && view <= 32u)
    {
        vec4 value = texture(diagnostic_texture, frag_texcoord);
        if (view == 29u) out_color = vec4(max(value.rgb, vec3(0)) / (vec3(1) + max(value.rgb, vec3(0))), 1);
        else out_color = vec4(vec3(view == 30u ? value.z / 16.0 : view == 31u ? value.w : value.a), 1);
        return;
    }
    if (view >= 23u && view <= 28u)
    {
        vec4 value = texture(diagnostic_texture, frag_texcoord);
        if (view <= 24u) out_color = vec4(max(value.rgb, vec3(0)) / (vec3(1) + max(value.rgb, vec3(0))), 1);
        else if (view == 25u || view == 26u) out_color = vec4(vec3(view == 25u ? value.g : value.b), 1);
        else if (view == 27u)
        {
            int code = int(value.a + 0.5);
            vec3 colors[10] = vec3[10](vec3(0),vec3(0,1,0),vec3(1,0,0),vec3(1,0,1),vec3(0,0,1),vec3(1,1,0),vec3(0,1,1),vec3(1,.5,0),vec3(1),vec3(.5,0,1));
            out_color = vec4(colors[clamp(code,0,9)],1);
        }
        else out_color = vec4(value.rgb,1);
        return;
    }
    if (view >= 20u && view <= 22u)
    {
        ivec2 extent = textureSize(diagnostic_texture, 0);
        ivec2 pixel = clamp(ivec2(source_uv * vec2(extent)), ivec2(0), extent - 1);
        vec2 interval = texelFetch(diagnostic_texture, pixel, 0).rg;
        bool valid = interval.x >= 0.0 && interval.y > 0.0 && interval.x <= interval.y;
        float value = view == 22u ? (valid ? 1.0 : 0.0)
            : valid ? (view == 20u ? interval.x : interval.y) / capture_constants.depth_params.x : 0.0;
        out_color = vec4(vec3(clamp(value, 0.0, 1.0)), 1.0);
        return;
    }
    if (view >= 17u && view <= 19u)
    {
        vec4 sample_value = texture(diagnostic_texture, frag_texcoord);
        out_color = view == 19u ? vec4(vec3(sample_value.a), 1.0)
            : vec4(max(sample_value.rgb, vec3(0.0)) / (vec3(1.0) + max(sample_value.rgb, vec3(0.0))), 1.0);
        return;
    }
    if (view == CAPTURE_FOG_TRANSMITTANCE)
    {
        float t = capture_constants.diagnostic_params.x > 0.5
                    ? texture(diagnostic_texture, frag_texcoord).a : 1.0;
        out_color = vec4(vec3(t), 1.0);
        return;
    }
    if (view == CAPTURE_MOTION_VECTORS)
    {
        vec4 motion = texture(gbuffer_motion, source_uv);
        out_color = vec4(motion.xy * 0.5 + 0.5, motion.w, 1.0);
        return;
    }
    float depth = texture(gbuffer_depth, source_uv).r;
    if (depth >= 0.999999)
    {
        float background = view == CAPTURE_LINEAR_DEPTH ||
                           view == CAPTURE_SHADOW_VISIBILITY ||
                           view == CAPTURE_SPOT_SHADOW_VISIBILITY ||
                           view == CAPTURE_POINT_SHADOW_VISIBILITY ? 1.0 : 0.0;
        out_color = vec4(vec3(background), 1.0);
        return;
    }

    if (view == CAPTURE_BASE_COLOR)
    {
        out_color = vec4(max(texture(gbuffer_albedo, source_uv).rgb, vec3(0.0)), 1.0);
        return;
    }
    if (view == CAPTURE_WORLD_NORMAL)
    {
        vec3 normal = normalize(texture(gbuffer_normal, source_uv).xyz);
        out_color = vec4(normal * 0.5 + 0.5, 1.0);
        return;
    }
    if (view == CAPTURE_MATERIAL_PARAMS)
    {
        out_color = vec4(clamp(texture(gbuffer_material, source_uv).rgb, 0.0, 1.0), 1.0);
        return;
    }

    vec3 world_position = reconstruct_world_position(source_uv, depth);
    if (view == CAPTURE_LINEAR_DEPTH)
    {
        vec4 view_position = capture_constants.view * vec4(world_position, 1.0);
        float normalized_depth = clamp(-view_position.z /
                                       max(capture_constants.depth_params.x, 1e-6),
                                       0.0, 1.0);
        out_color = vec4(vec3(normalized_depth), 1.0);
        return;
    }

    vec3 normal_sample = texture(gbuffer_normal, source_uv).xyz;
    vec3 normal = dot(normal_sample, normal_sample) > 1e-8
                      ? normalize(normal_sample)
                      : vec3(0.0, 0.0, 1.0);
    float visibility = shadow_visibility(world_position, normal);
    if (view == CAPTURE_SPOT_SHADOW_VISIBILITY)
    {
        visibility = spot_shadow_visibility(world_position, normal);
    }
    if (view == CAPTURE_POINT_SHADOW_VISIBILITY)
    {
        visibility = point_shadow_visibility(world_position, normal,
                                              capture_constants.light_direction_and_view.xyz);
    }
    out_color = vec4(vec3(visibility), 1.0);
}
