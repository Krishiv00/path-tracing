#version 460 core

out vec4 FragColor;

struct Surface {
    vec3 Position;
    float Distance;
    vec3 Normal;
    float Filter;
    vec3 Albedo;
};

layout(std430, binding = 4) readonly buffer SurfaceBuffer {
    Surface u_Surfaces[];
};

layout(std430, binding = 5) readonly buffer LightingBuffer {
    vec4 u_Lighting[];
};

uniform int u_Width;

void main() {
    const uvec2 pixel = uvec2(gl_FragCoord.xy);
    const uint index = pixel.y * uint(u_Width) + pixel.x;

    FragColor = vec4(u_Lighting[index].rgb * u_Surfaces[index].Albedo, 1.0);
}
