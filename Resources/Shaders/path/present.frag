#version 460 core

out vec4 FragColor;

layout(std430, binding = 4) readonly buffer AccumulationBuffer {
    vec4 u_Accumulation[];
};

uniform int u_Width;

void main() {
    const uvec2 pixel = uvec2(gl_FragCoord.xy);

    FragColor = vec4(u_Accumulation[pixel.y * uint(u_Width) + pixel.x].rgb, 1.0);
}
