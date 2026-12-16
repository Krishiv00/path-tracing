#version 460 core

out vec4 FragColor;

in vec3 v_Normal;
in vec3 v_Color;
in vec3 v_Position;

struct Light {
    vec3 Position;
    float Size;
    vec3 Color;
};

const vec3 LightDir = normalize(vec3(-0.5, 1.0, 0.3));

layout(std430, binding = 8) readonly buffer LightBuffer {
    Light u_Lights[];
};

void main() {
    const vec3 normal = normalize(v_Normal);
    const float diffuse = max(dot(normal, LightDir), 0.0);
    vec3 light = vec3(0.2 + 0.8 * diffuse);

    for (int i = 0; i < u_Lights.length(); ++i) {
        const vec3 offset = u_Lights[i].Position - v_Position;
        const float falloff = u_Lights[i].Size / max(dot(offset, offset), u_Lights[i].Size);

        light += u_Lights[i].Color * max(dot(normal, normalize(offset)), 0.0) * falloff;
    }

    FragColor = vec4(v_Color * light, 1);
}
