#version 460 core

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Origin;
layout(location = 2) in float a_Radius;
layout(location = 3) in vec3 a_Color;
layout(location = 4) in float a_Emissive;

out vec3 v_Normal;
out vec3 v_Color;
out vec3 v_Position;
flat out float v_Emissive;

uniform mat4 u_Camera;

void main() {
    gl_Position = u_Camera * vec4(a_Origin + a_Position * a_Radius, 1);
    v_Normal = a_Position;
    v_Color = a_Color;
    v_Emissive = a_Emissive;
    v_Position = a_Origin + a_Position * a_Radius;
}
