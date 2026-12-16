#version 460 core

out vec4 FragColor;

in vec3 v_Normal;
in vec3 v_Color;
in vec3 v_Position;

struct Light {
    vec3 Position;
    float Size;
    vec3 Color;
    vec3 Direction;
};

const vec3 LightDir = normalize(vec3(-0.5, 1.0, 0.3));

layout(std430, binding = 8) readonly buffer LightBuffer {
    Light u_Lights[];
};

uniform int u_LightCount;

void main() {
    const vec3 normal = normalize(v_Normal);
    const float diffuse = max(dot(normal, LightDir), 0.0);
    vec3 light = vec3(0.2 + 0.8 * diffuse);

    for (int i = 0; i < u_LightCount; ++i) {
        const vec3 offset = u_Lights[i].Position - v_Position;
        const float distance2 = max(dot(offset, offset), 1e-8);
        const vec3 toLight = offset * inversesqrt(distance2);
        const float falloff = u_Lights[i].Size / max(distance2, u_Lights[i].Size);

        const vec3 direction = u_Lights[i].Direction;
        const float facing = dot(direction, direction) > 0.5 ? abs(dot(direction, toLight)) : 1.0;

        light += u_Lights[i].Color * max(dot(normal, toLight), 0.0) * facing * falloff;
    }

    FragColor = vec4(v_Color * light, 1);
}
