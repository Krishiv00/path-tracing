#version 460 core

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Origin;
layout(location = 2) in float a_Radius;
layout(location = 3) in vec3 a_Color;
layout(location = 4) in float a_Emissive;
layout(location = 5) in vec4 a_Params;

out vec3 v_Normal;
out vec3 v_Color;
out vec3 v_Position;
out vec2 v_UV;
flat out float v_Emissive;
flat out vec4 v_Params;
flat out vec4 v_Layers;

uniform mat4 u_Camera;

void main() {
    gl_Position = u_Camera * vec4(a_Origin + a_Position * a_Radius, 1);
    v_Normal = a_Position;
    v_Color = a_Color;
    v_Emissive = a_Emissive;
    v_Position = a_Origin + a_Position * a_Radius;
    v_UV = vec2(0.0);
    v_Params = a_Params;
    v_Layers = vec4(-1.0);
}
