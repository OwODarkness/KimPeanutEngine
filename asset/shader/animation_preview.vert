#version 450

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;

layout(std140, row_major, binding = 0) uniform Draw
{
    mat4 view_projection;
    vec4 base_color;
    int weight_bone;
} draw_data;
layout(std430, row_major, binding = 1) readonly buffer Pose { mat4 skin[]; };
layout(std430, binding = 2) readonly buffer Skinning { uvec4 influences[]; };
layout(std430, binding = 4) readonly buffer Skeleton { uint nodes[]; };

layout(location = 0) out vec3 frag_normal;
layout(location = 1) out vec2 frag_uv;
layout(location = 2) out vec4 frag_color;
layout(location = 3) out float frag_weight;

void main()
{
    // The immutable influence stream packs four u16 indices and four UNORM16 weights.
#if KP_GRAPHICS_API_VULKAN
    uvec4 data = influences[gl_VertexIndex];
#else
    uvec4 data = influences[gl_VertexID];
#endif
    uvec4 joints = uvec4(data.x & 65535u, data.x >> 16, data.y & 65535u, data.y >> 16);
    vec4 weights = vec4(unpackUnorm2x16(data.z), unpackUnorm2x16(data.w));
    mat4 model = weights.x * skin[joints.x] + weights.y * skin[joints.y]
               + weights.z * skin[joints.z] + weights.w * skin[joints.w];
    gl_Position = draw_data.view_projection * model * vec4(position, 1.0);
#if KP_GRAPHICS_API_VULKAN
    gl_Position.z = 0.5 * (gl_Position.z + gl_Position.w);
#endif

    // Cofactors avoid an inverse of a singular matrix at a collapsed joint.
    mat3 m = mat3(model);
    mat3 cofactors = mat3(cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1]));
    vec3 n = cofactors * normal;
    if (dot(m[0], cofactors[0]) < 0.0) n = -n;
    frag_normal = dot(n, n) > 0.0 ? normalize(n) : vec3(0, 0, 1);
    frag_uv = uv;
    frag_color = draw_data.base_color;
    frag_weight = -1.0;
    if (draw_data.weight_bone >= 0)
    {
        // A single node may have a different inverse bind in each mesh.
        uvec4 linked = uvec4(nodes[joints.x], nodes[joints.y], nodes[joints.z], nodes[joints.w]);
        frag_weight = dot(weights, vec4(equal(linked, uvec4(nodes[draw_data.weight_bone]))));
    }
}
