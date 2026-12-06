#version 450

// Deferred G-buffer vertex stage. The pipeline declares the canonical
// 5-attribute layout (position/normal/texcoord/tangent/bitangent) that
// data::Vertex carries; see render_resource_resolver.cpp. World-space TBN is
// the audited convention: transpose(inverse(mat3(model))) + mat3(T,B,N).

layout(binding = 0) uniform PerPassData{
	mat4 view;
	mat4 proj;
	mat4 previous_view;
	mat4 previous_proj;
	vec4 temporal_params;
	vec4 history_params;
}pass_data;

#if KP_CLUSTER_GPU
struct ClusterInstanceData {
    mat4 model; mat4 previous_submitted_model; vec4 temporal_state; vec4 temporal_identity;
    uvec4 source; uvec4 ranges;
};
layout(std430,binding=10) readonly buffer ClusterInstances {ClusterInstanceData cluster_instances[];};
layout(std430,binding=11) readonly buffer ClusterDraws {uvec4 cluster_draws[];};
layout(location=5) flat out uint frag_instance_index;
layout(location=7) flat out uint frag_triangle_base;
#define object_data cluster_instances[frag_instance_index]
#elif KP_SCENE_INSTANCING
struct InstanceObjectData {
	mat4 model;
	mat4 previous_submitted_model;
	vec4 temporal_state;
	vec4 temporal_identity;
};
layout(std140, binding = 1) uniform InstanceObjects { InstanceObjectData objects[64]; } instance_data;
layout(location = 5) flat out uint frag_instance_index;
#if KP_GRAPHICS_API_VULKAN
#define object_data instance_data.objects[gl_InstanceIndex]
#else
#define object_data instance_data.objects[gl_InstanceID]
#endif
#else
layout(binding = 1) uniform PerObjectData{
	mat4 model;
	mat4 previous_submitted_model;
	vec4 temporal_state;
	vec4 temporal_identity;
}object_data;
#endif

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_texcoord;
layout(location = 3) in vec3 in_tangent;
layout(location = 4) in vec3 in_bitangent;

layout(location = 0) out vec2 frag_texcoord;
layout(location = 1) out vec3 frag_T;
layout(location = 2) out vec3 frag_B;
layout(location = 3) out vec3 frag_N;
layout(location = 4) out vec3 frag_local_position;
#if KP_CLUSTER_DIAGNOSTIC
layout(location = 6) flat out uint frag_cluster_id;
#endif

void main() {
#if KP_CLUSTER_GPU
#if KP_GRAPHICS_API_VULKAN
    uvec4 draw_record=cluster_draws[uint(gl_InstanceIndex)];
#else
    uvec4 draw_record=cluster_draws[uint(gl_InstanceID)];
#endif
    frag_instance_index=draw_record.x;
    frag_triangle_base=draw_record.z;
#endif
#if KP_CLUSTER_DIAGNOSTIC
#if KP_CLUSTER_GPU
    frag_cluster_id = draw_record.y==0xffffffffu?0u:draw_record.y+1u;
#elif KP_GRAPHICS_API_VULKAN
    frag_cluster_id = uint(gl_InstanceIndex);
#else
    frag_cluster_id = 0u;
#endif
#endif
#if KP_SCENE_INSTANCING
#if KP_GRAPHICS_API_VULKAN
    frag_instance_index = uint(gl_InstanceIndex);
#else
    frag_instance_index = uint(gl_InstanceID);
#endif
#endif
    mat3 normal_mat = transpose(inverse(mat3(object_data.model)));
    vec3 world_tangent = normal_mat * in_tangent;
    vec3 world_bitangent = normal_mat * in_bitangent;
    vec3 world_normal = normal_mat * in_normal;
    frag_T = dot(world_tangent, world_tangent) > 1e-8
                 ? normalize(world_tangent)
                 : vec3(0.0);
    frag_B = dot(world_bitangent, world_bitangent) > 1e-8
                 ? normalize(world_bitangent)
                 : vec3(0.0);
    frag_N = dot(world_normal, world_normal) > 1e-8
                 ? normalize(world_normal)
                 : vec3(0.0, 0.0, 1.0);
    frag_texcoord = in_texcoord;
    frag_local_position = in_position;

    vec4 world_pos = object_data.model * vec4(in_position, 1.0);
    gl_Position = pass_data.proj * pass_data.view * world_pos;
#if KP_GRAPHICS_API_VULKAN
    // Shared camera matrices use [-W,+W] clip depth; Vulkan requires [0,+W].
    gl_Position.z = 0.5 * (gl_Position.z + gl_Position.w);
#endif
}
