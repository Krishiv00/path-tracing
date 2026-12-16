#version 460 core

out vec4 FragColor;

in vec3 v_Direction;

vec3 SkyColor(vec3 direction) {
    const float t = 0.5 * (direction.y + 1.0);
    return mix(vec3(1.0), vec3(0.5, 0.7, 1.0), t);
}

void main() {
    FragColor = vec4(SkyColor(normalize(v_Direction)), 1.0);
}
