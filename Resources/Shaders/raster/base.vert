#version 460 core

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Normal;
layout(location = 2) in vec3 a_Color;
layout(location = 3) in float a_Emissive;
layout(location = 4) in vec2 a_UV;
layout(location = 5) in vec4 a_Params;
layout(location = 6) in vec4 a_Layers;

out vec3 v_Normal;
out vec3 v_Color;
out vec3 v_Position;
out vec2 v_UV;
flat out float v_Emissive;
flat out vec4 v_Params;
flat out vec4 v_Layers;

uniform mat4 u_Camera;
uniform mat4 u_Model;
uniform mat4 u_NormalMatrix;

void main() {
    const vec4 world = u_Model * vec4(a_Position, 1);

    gl_Position = u_Camera * world;
    v_Normal = mat3(u_NormalMatrix) * a_Normal;
    v_Color = a_Color;
    v_Emissive = a_Emissive;
    v_Position = world.xyz;
    v_UV = a_UV;
    v_Params = a_Params;
    v_Layers = a_Layers;
}
