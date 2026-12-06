#version 450

#if KP_CLUSTER_DIAGNOSTIC
layout(location = 6) flat in uint frag_cluster_id;
#endif

// Deferred G-buffer fragment stage. Outputs a 7-color MRT + depth:
//   loc0 albedo   RGBA8_UNORM linear   base_color.rgb * sRGB-sampled albedo
//   loc1 normal   RGBA16F  world normal XYZ / previous-view surface depth W
//   loc2 material RGBA8_UNORM linear   metallic R / roughness G / occlusion B
//   loc3 selection R8_UNORM            selected object mask
//   loc4 motion   RGBA16F               previous-minus-current UV, view depth, validity
//   loc5 identity RGBA8_UNORM           exact renderable handle ID+1 bytes (zero is invalid)
//   loc6 emissive RGBA16F              authored linear emitted radiance / surface validity
// The constants block is the StandardPbr ABI shared with
// material_asset_resolver.cpp: base_color@0, metallic@16, roughness@20,
// occlusion@24, emissive@32, texture_channels@48, normal_scale@64,
// alpha_cutoff@68. Textures wins over scalars in the resolver, so
// here scalars are always multiplied (identity default when no texture).

layout(binding = 2) uniform sampler2D base_color_texture;
layout(binding = 3) uniform KpMaterialData
{
    vec4 base_color;
    float metallic;
    float roughness;
    float occlusion;
    vec4 emissive;
    vec4 texture_channels;
    float normal_scale;
    float alpha_cutoff;
} material_data;
layout(binding = 5) uniform sampler2D normal_texture;
layout(binding = 6) uniform sampler2D metallic_texture;
layout(binding = 7) uniform sampler2D roughness_texture;
layout(binding = 8) uniform sampler2D occlusion_texture;
#if !KP_CLUSTER_GPU
layout(std140, binding = 9) uniform SelectionData
{
#if KP_SCENE_INSTANCING
    vec4 selected[64];
#else
    vec4 selected;
#endif
} selection_data;
#endif

layout(binding = 0) uniform PerPassData
{
    mat4 view;
    mat4 proj;
    mat4 previous_view;
    mat4 previous_proj;
    vec4 temporal_params;
    vec4 history_params;
} pass_data;
#if KP_CLUSTER_GPU
struct ClusterInstanceData {
    mat4 model; mat4 previous_submitted_model; vec4 temporal_state; vec4 temporal_identity;
    uvec4 source; uvec4 ranges;
};
layout(std430,binding=10) readonly buffer ClusterInstances {ClusterInstanceData cluster_instances[];};
layout(std430,binding=11) readonly buffer ClusterDraws {uvec4 cluster_draws[];};
layout(location=5) flat in uint frag_instance_index;
layout(location=7) flat in uint frag_triangle_base;
#define object_data cluster_instances[frag_instance_index]
#elif KP_SCENE_INSTANCING
struct InstanceObjectData {
    mat4 model;
    mat4 previous_submitted_model;
    vec4 temporal_state;
    vec4 temporal_identity;
};
layout(std140, binding = 1) uniform InstanceObjects { InstanceObjectData objects[64]; } instance_data;
layout(location = 5) flat in uint frag_instance_index;
#define object_data instance_data.objects[frag_instance_index]
#else
layout(binding = 1) uniform PerObjectData
{
    mat4 model;
    mat4 previous_submitted_model;
    vec4 temporal_state;
    vec4 temporal_identity;
} object_data;
#endif

layout(location = 0) in vec2 frag_texcoord;
layout(location = 1) in vec3 frag_T;
layout(location = 2) in vec3 frag_B;
layout(location = 3) in vec3 frag_N;
layout(location = 4) in vec3 frag_local_position;

layout(location = 0) out vec4 out_albedo;
layout(location = 1) out vec4 out_normal;
layout(location = 2) out vec4 out_material;
layout(location = 3) out float out_selection;
layout(location = 4) out vec4 out_motion;
layout(location = 5) out vec4 out_identity;
layout(location = 6) out vec4 out_emissive;

vec2 ClipToTopLeftUv(vec4 clip_position)
{
    return vec2(clip_position.x / clip_position.w * 0.5 + 0.5,
                0.5 - clip_position.y / clip_position.w * 0.5);
}

bool IsInsideClip(vec4 clip_position)
{
    if (clip_position.w <= 1e-6 || any(isnan(clip_position)) || any(isinf(clip_position)))
        return false;
#if KP_GRAPHICS_API_VULKAN
    return clip_position.z >= 0.0 && clip_position.z <= clip_position.w;
#else
    return clip_position.z >= -clip_position.w && clip_position.z <= clip_position.w;
#endif
}

void main()
{
    // Temporal coverage retains a finer texture band than a single raster sample.
    const float mip_bias = -0.5 * pass_data.history_params.w;
    // Hardware sRGB decode linearizes the base-color fetch.
    vec4 base_sample = texture(base_color_texture, frag_texcoord, mip_bias);
    if (material_data.alpha_cutoff > 0.0 && base_sample.a < material_data.alpha_cutoff)
    {
        discard;
    }
    vec3 albedo = material_data.base_color.rgb * base_sample.rgb;

    // Tangent-degenerate guard: data::Vertex zero-fills tangents for meshes
    // without UVs, so a zero-length T/B falls back to the geometric normal.
    // Normal products use BC5_UNORM when the compressed profile is selected.
    // BC5 stores tangent-space X/Y in RG; reconstruct the positive-Z
    // hemisphere instead of reading the format's unused B channel. This is
    // also valid for the portable RGBA8 normal product and keeps both paths
    // on the same tangent-normal convention.
    vec2 tangent_xy = texture(normal_texture, frag_texcoord, mip_bias).rg * 2.0 - 1.0;
    tangent_xy *= material_data.normal_scale;
    vec3 tangent_normal = vec3(
        tangent_xy,
        sqrt(max(0.0, 1.0 - dot(tangent_xy, tangent_xy))));
    tangent_normal = normalize(tangent_normal);
    vec3 normal = frag_N;
    if (dot(normal, normal) > 1e-8)
    {
        normal = normalize(normal);
    }
    else
    {
        normal = vec3(0.0, 0.0, 1.0);
    }
    if (dot(frag_T, frag_T) > 1e-8 && dot(frag_B, frag_B) > 1e-8)
    {
        vec3 tangent = frag_T - normal * dot(normal, frag_T);
        if (dot(tangent, tangent) > 1e-8)
        {
            tangent = normalize(tangent);
            vec3 bitangent = normalize(cross(normal, tangent));
            if (dot(bitangent, frag_B) < 0.0)
            {
                bitangent = -bitangent;
            }
            normal = normalize(mat3(tangent, bitangent, normal) * tangent_normal);
        }
    }

    vec4 metallic_sample = texture(metallic_texture, frag_texcoord, mip_bias);
    vec4 roughness_sample = texture(roughness_texture, frag_texcoord, mip_bias);
    vec4 occlusion_sample = texture(occlusion_texture, frag_texcoord, mip_bias);
    float metallic = material_data.metallic *
                     (material_data.texture_channels.x < 0.5 ? metallic_sample.r :
                      material_data.texture_channels.x < 1.5 ? metallic_sample.g :
                      material_data.texture_channels.x < 2.5 ? metallic_sample.b : metallic_sample.a);
    float roughness = material_data.roughness *
                      (material_data.texture_channels.y < 0.5 ? roughness_sample.r :
                       material_data.texture_channels.y < 1.5 ? roughness_sample.g :
                       material_data.texture_channels.y < 2.5 ? roughness_sample.b : roughness_sample.a);
    float occlusion = material_data.occlusion *
                      (material_data.texture_channels.z < 0.5 ? occlusion_sample.r :
                       material_data.texture_channels.z < 1.5 ? occlusion_sample.g :
                       material_data.texture_channels.z < 2.5 ? occlusion_sample.b : occlusion_sample.a);

    out_albedo = vec4(albedo, base_sample.a * material_data.base_color.a);
    out_normal = vec4(normal, 1.0);
    out_material = vec4(metallic, roughness, occlusion, 1.0);
    out_emissive = vec4(max(material_data.emissive.rgb, vec3(0.0)), 1.0);
#if KP_CLUSTER_GPU
    out_selection=float(object_data.ranges.z&1u);
#elif KP_SCENE_INSTANCING
    out_selection = selection_data.selected[frag_instance_index].x;
#else
    out_selection = selection_data.selected.x;
#endif

    vec4 local_position = vec4(frag_local_position, 1.0);
    vec4 current_world = object_data.model * local_position;
    vec4 current_clip = pass_data.proj * pass_data.view * current_world;
    vec4 previous_world = object_data.previous_submitted_model * local_position;
    vec4 previous_clip = pass_data.previous_proj * pass_data.previous_view * previous_world;
#if KP_GRAPHICS_API_VULKAN
    current_clip.z = 0.5 * (current_clip.z + current_clip.w);
    previous_clip.z = 0.5 * (previous_clip.z + previous_clip.w);
#endif
    vec2 current_uv = ClipToTopLeftUv(current_clip) - pass_data.temporal_params.zw;
    vec2 previous_uv = ClipToTopLeftUv(previous_clip) - pass_data.history_params.yz;
    bool valid = pass_data.history_params.x > 0.5 &&
                 object_data.temporal_state.x > 0.5 &&
                 IsInsideClip(current_clip) && IsInsideClip(previous_clip) &&
                 all(greaterThanEqual(current_uv, vec2(0.0))) &&
                 all(lessThanEqual(current_uv, vec2(1.0))) &&
                 all(greaterThanEqual(previous_uv, vec2(0.0))) &&
                 all(lessThanEqual(previous_uv, vec2(1.0)));
    float view_depth = max(0.0, -(pass_data.view * current_world).z);
    out_normal.w = max(0.0, -(pass_data.previous_view * previous_world).z);
    out_motion = vec4(valid ? previous_uv - current_uv : vec2(0.0),
                      view_depth, valid ? 1.0 : 0.0);
    out_identity = object_data.temporal_identity;
#if KP_TRIANGLE_DIAGNOSTIC || KP_CLUSTER_DIAGNOSTIC
#if KP_CLUSTER_DIAGNOSTIC
    uint id = frag_cluster_id;
#else
    uint id = uint(gl_PrimitiveID);
#if KP_CLUSTER_GPU
    id += frag_triangle_base;
#endif
#endif
    id ^= id >> 16;
    id *= 0x7feb352du;
    id ^= id >> 15;
    id *= 0x846ca68bu;
    id ^= id >> 16;
    vec3 palette = 0.15 + 0.85 * vec3(id & 255u, (id >> 8) & 255u,
                                    (id >> 16) & 255u) / 255.0;
#if KP_CLUSTER_DIAGNOSTIC
    if (frag_cluster_id == 0u) palette = vec3(0.25);
#endif
    // Black metallic base removes reflected light; emission carries the ID color.
    out_albedo = vec4(0.0, 0.0, 0.0, 1.0);
    out_material = vec4(1.0, 1.0, 0.0, 1.0);
    out_emissive = vec4(palette, 1.0);
#endif
}
