#version 460 core

out vec4 FragColor;

in vec3 v_Normal;
in vec3 v_Color;

const vec3 LightDir = normalize(vec3(-0.5, 1.0, 0.3));

void main() {
    float diffuse = max(dot(normalize(v_Normal), LightDir), 0.0);
    FragColor = vec4(v_Color * (0.2 + 0.8 * diffuse), 1);
}
