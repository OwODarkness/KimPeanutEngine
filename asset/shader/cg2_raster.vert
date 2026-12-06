#version 450
layout(location = 0) in vec2 position;
layout(location = 0) out vec3 color;
layout(set = 0, binding = 0, std430) readonly buffer Scratch { uint scratch[]; };
void main()
{
    gl_Position = vec4(position, 0, 1);
    color = scratch[0] == 1 && gl_InstanceIndex == 7 ? vec3(0, 1, 0) : vec3(1, 0, 1);
}
