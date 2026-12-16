#version 460 core

layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Center;
layout(location = 2) in vec2 a_Local;
layout(location = 3) in vec3 a_Color;
layout(location = 4) in vec2 a_Ring;

uniform mat4 u_VP;

out vec3 v_World;
out vec3 v_Center;
out vec2 v_Local;
out vec3 v_Color;
flat out vec2 v_Ring;

void main() {
    gl_Position = u_VP * vec4(a_Position, 1.0);

    v_World = a_Position;
    v_Center = a_Center;
    v_Local = a_Local;
    v_Color = a_Color;
    v_Ring = a_Ring;
}
