#version 460 core

out vec4 FragColor;

in vec3 v_World;
in vec3 v_Center;
in vec2 v_Local;
in vec3 v_Color;
flat in vec2 v_Ring;

uniform vec3 u_Eye;

void main() {
    const float f = length(v_Local) - v_Ring.x;
    const float slope = max(length(vec2(dFdx(f), dFdy(f))), 1e-6);

    float alpha = clamp(v_Ring.y + 0.5 - abs(f) / slope, 0.0, 1.0);
    if (alpha <= 0.0) discard;

    const float facing = dot(normalize(v_World - v_Center), normalize(u_Eye - v_Center));
    alpha *= mix(0.3, 1.0, smoothstep(-0.05, 0.05, facing));

    FragColor = vec4(v_Color, alpha);
}
