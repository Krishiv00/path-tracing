#version 460 core

out vec3 v_Direction;

uniform mat4 u_InverseCamera;
uniform vec3 u_CameraPosition;

void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2) * 2.0 - 1.0;
    gl_Position = vec4(p, 0.0, 1.0);

    vec4 far = u_InverseCamera * vec4(p, 1.0, 1.0);
    v_Direction = far.xyz / far.w - u_CameraPosition;
}
