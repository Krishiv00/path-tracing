#version 460 core

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Normal;
layout(location = 2) in vec3 a_Color;

out vec3 v_Normal;
out vec3 v_Color;
out vec3 v_Position;

uniform mat4 u_Camera;

void main() {
    gl_Position = u_Camera * vec4(a_Position, 1);
    v_Normal = a_Normal;
    v_Color = a_Color;
    v_Position = a_Position;
}
