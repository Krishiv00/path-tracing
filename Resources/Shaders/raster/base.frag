#version 460 core

out vec4 FragColor;

in vec3 v_Normal;
in vec3 v_Color;
in vec3 v_Position;
in vec2 v_UV;
flat in float v_Emissive;
flat in vec4 v_Params;
flat in vec4 v_Layers;

struct Light {
    vec3 Position;
    float Size;
    vec3 Color;
    vec3 Direction;
};

const float Pi = 3.14159265;
const vec3 LightDir = normalize(vec3(-0.5, 1.0, 0.3));

layout(std430, binding = 0) readonly buffer LightBuffer {
    Light u_Lights[];
};

uniform int u_LightCount;
uniform int u_Sky;
uniform int u_Pass;
uniform vec3 u_CameraPosition;
uniform sampler2DArray u_Textures;

vec3 SkyColor(vec3 direction) {
    return mix(vec3(1.0), vec3(0.5, 0.7, 1.0), 0.5 * (direction.y + 1.0));
}

vec3 SrgbToLinear(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), greaterThan(c, vec3(0.04045)));
}

vec3 Schlick(vec3 f0, float cosine) {
    return f0 + (1.0 - f0) * pow(1.0 - clamp(cosine, 0.0, 1.0), 5.0);
}

float Luminance(vec3 c) {
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

void main() {
    const float transmission = v_Params.z;

    if ((transmission > 0.0) != (u_Pass == 1)) discard;

    if (v_Emissive > 0.5) {
        FragColor = vec4(v_Color, 1);
        return;
    }

    vec3 base = v_Color;
    if (v_Layers.x >= 0.0) base *= SrgbToLinear(texture(u_Textures, vec3(v_UV, v_Layers.x)).rgb);

    float roughness = clamp(v_Params.x, 0.0, 1.0);
    float metallic = clamp(v_Params.y, 0.0, 1.0);
    if (v_Layers.y >= 0.0) roughness *= texture(u_Textures, vec3(v_UV, v_Layers.y)).r;
    if (v_Layers.z >= 0.0) metallic *= texture(u_Textures, vec3(v_UV, v_Layers.z)).r;

    vec3 normal = normalize(v_Normal);

    const vec3 facing = cross(dFdx(v_Position), dFdy(v_Position));
    if (dot(normal, facing) < 0.0) normal = -normal;

    if (v_Layers.w >= 0.0) {
        const vec3 dp1 = dFdx(v_Position), dp2 = dFdy(v_Position);
        const vec2 duv1 = dFdx(v_UV), duv2 = dFdy(v_UV);

        const vec3 dp2perp = cross(dp2, normal);
        const vec3 dp1perp = cross(normal, dp1);
        const vec3 tangent = dp2perp * duv1.x + dp1perp * duv2.x;
        const vec3 bitangent = dp2perp * duv1.y + dp1perp * duv2.y;
        const float scale = inversesqrt(max(max(dot(tangent, tangent), dot(bitangent, bitangent)), 1e-20));

        const vec3 map = texture(u_Textures, vec3(v_UV, v_Layers.w)).xyz * 2.0 - 1.0;
        normal = normalize(tangent * scale * map.x + bitangent * scale * map.y + normal * max(map.z, 1e-3));
    }

    const vec3 view = normalize(u_CameraPosition - v_Position);
    const float NoV = max(dot(normal, view), 1e-3);

    const float ior = max(v_Params.w, 1.0);
    const float f0d = pow((ior - 1.0) / (ior + 1.0), 2.0);
    const vec3 f0 = mix(vec3(f0d), base, metallic);
    const vec3 diffuseColor = base * (1.0 - metallic);

    const float alpha = max(roughness * roughness, 0.03);
    const float a2 = alpha * alpha;
    const float shininess = 2.0 / a2 - 2.0;

    const vec3 ambientDirection = reflect(-view, normal);
    const float diffuseSky = max(dot(normal, LightDir), 0.0);

    vec3 diffuseLight = u_Sky != 0 ? vec3(0.2 + 0.8 * diffuseSky) : vec3(0.0);
    vec3 specularLight = vec3(0.0);

    for (int i = 0; i < u_LightCount; ++i) {
        const vec3 offset = u_Lights[i].Position - v_Position;
        const float distance2 = max(dot(offset, offset), 1e-8);
        const vec3 toLight = offset * inversesqrt(distance2);
        const float falloff = u_Lights[i].Size / max(distance2, u_Lights[i].Size);

        const vec3 direction = u_Lights[i].Direction;
        const float side = dot(direction, direction) > 0.5 ? abs(dot(direction, toLight)) : 1.0;

        const vec3 radiance = u_Lights[i].Color * side * falloff;
        const float NoL = max(dot(normal, toLight), 0.0);

        const vec3 halfway = normalize(toLight + view);
        const float NoH = max(dot(normal, halfway), 0.0);

        const float lobe = (shininess + 2.0) / (2.0 * Pi) * pow(NoH, shininess);

        diffuseLight += radiance * NoL;
        specularLight += radiance * NoL * lobe * 0.25 * a2 * Pi * Schlick(f0, max(dot(view, halfway), 0.0));
    }

    const vec3 fresnelView = Schlick(f0, NoV) * (1.0 - 0.7 * roughness);

    vec3 color = diffuseColor * diffuseLight * (1.0 - transmission) + specularLight;
    color += fresnelView * (u_Sky != 0 ? SkyColor(ambientDirection) * 0.5 : vec3(0.04)) * (1.0 - roughness);

    if (transmission > 0.0) {
        const float fresnel = Schlick(vec3(f0d), NoV).x;
        const float blocked = 1.0 - transmission * (1.0 - fresnel) * (0.35 + 0.65 * Luminance(base));

        color += base * transmission * 0.08;
        FragColor = vec4(color, clamp(blocked, 0.0, 1.0));
        return;
    }

    FragColor = vec4(color, 1);
}
