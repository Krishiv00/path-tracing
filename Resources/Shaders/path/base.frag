#version 460 core

in vec2 v_Screen;

struct Ray {
    vec3 Origin;
    vec3 Direction;
    vec3 Color;
};

struct Camera {
    vec3 Position;
    vec3 Forward;
    vec3 Right;
    vec3 Up;
    float Aspect;
    float Fov;
};

uniform Camera u_Camera;

struct Material {
    vec3 Color;
    float Emission;
    float Roughness;
};

struct Triangle {
    vec3 A;
    vec3 Edge1;
    vec3 Edge2;
};

struct Sphere {
    vec3 Origin;
    float Radius;
};

struct Node {
    vec3 Min;
    uint First;
    vec3 Max;
    uint Count;
};

layout(std430, binding = 0) readonly buffer TriangleBuffer {
    Triangle u_Triangles[];
};

layout(std430, binding = 1) readonly buffer SphereBuffer {
    Sphere u_Spheres[];
};

layout(std430, binding = 2) readonly buffer NodeBuffer {
    Node u_Nodes[];
};

layout(std430, binding = 3) readonly buffer MaterialBuffer {
    Material u_Materials[];
};

struct Surface {
    vec3 Position;
    float Distance;
    vec3 Normal;
    float Filter;
    vec3 Albedo;
};

layout(std430, binding = 4) writeonly buffer SurfaceBuffer {
    Surface u_Surfaces[];
};

layout(std430, binding = 5) writeonly buffer LightingBuffer {
    vec4 u_Lighting[];
};

layout(std430, binding = 7) buffer AccumulationBuffer {
    vec4 u_Accumulation[];
};

uniform int u_Width;
uniform int u_Frame;
uniform int u_Samples;
uniform int u_Bounces;

Ray ShootRay(vec2 screen) {
    const float scale = tan(u_Camera.Fov * 0.5);

    const vec3 direction = normalize(
        u_Camera.Forward +
        u_Camera.Right * (screen.x * u_Camera.Aspect * scale) +
        u_Camera.Up * (screen.y * scale)
    );

    return Ray(u_Camera.Position, direction, vec3(1.0));
}

const float Pi = 3.14159265;
const float Epsilon = 0.001;
const float MaxDistance = 1e30;

uint Hash(uint value) {
    const uint state = value * 747796405u + 2891336453u;
    const uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

float RandomFloat(inout uint seed) {
    seed = Hash(seed);
    return float(seed) / 4294967295.0;
}

vec3 RandomUnitVector(inout uint seed) {
    const float z = 1.0 - 2.0 * RandomFloat(seed);
    const float phi = 2.0 * Pi * RandomFloat(seed);
    const float r = sqrt(max(0.0, 1.0 - z * z));

    return vec3(r * cos(phi), r * sin(phi), z);
}

struct HitInfo {
    bool Hit;
    float Distance;
    vec3 Point;
    vec3 Normal;
    Material Mat;
    uint Index;
    bool IsSphere;
};

float IntersectTriangle(Ray ray, Triangle tri) {
    const vec3 p = cross(ray.Direction, tri.Edge2);
    const float det = dot(tri.Edge1, p);
    if (abs(det) < 1e-8) return -1.0;

    const float invDet = 1.0 / det;
    const vec3 s = ray.Origin - tri.A;
    const float u = dot(s, p) * invDet;
    if (u < 0.0 || u > 1.0) return -1.0;

    const vec3 q = cross(s, tri.Edge1);
    const float v = dot(ray.Direction, q) * invDet;
    if (v < 0.0 || u + v > 1.0) return -1.0;

    return dot(tri.Edge2, q) * invDet;
}

float IntersectSphere(Ray ray, Sphere sphere) {
    const vec3 oc = ray.Origin - sphere.Origin;
    const float b = dot(oc, ray.Direction);
    const float c = dot(oc, oc) - sphere.Radius * sphere.Radius;

    const float discriminant = b * b - c;
    if (discriminant < 0.0) return -1.0;

    const float root = sqrt(discriminant);
    const float near = -b - root;

    return near > Epsilon ? near : -b + root;
}

const uint SphereFlag = 0x80000000u;
const int StackSize = 64;

float IntersectBox(vec3 origin, vec3 invDirection, uint node, float closest) {
    const vec3 t0 = (u_Nodes[node].Min - origin) * invDirection;
    const vec3 t1 = (u_Nodes[node].Max - origin) * invDirection;

    const vec3 tMin = min(t0, t1);
    const vec3 tMax = max(t0, t1);

    const float near = max(max(tMin.x, tMin.y), max(tMin.z, 0.0));
    const float far = min(min(tMax.x, tMax.y), tMax.z);

    return near <= far && near < closest ? near : MaxDistance;
}

void IntersectLeaf(Ray ray, Node leaf, inout HitInfo hit) {
    const bool isSphere = (leaf.Count & SphereFlag) != 0u;
    const uint end = leaf.First + (leaf.Count & ~SphereFlag);

    for (uint i = leaf.First; i < end; ++i) {
        const float t = isSphere ? IntersectSphere(ray, u_Spheres[i]) : IntersectTriangle(ray, u_Triangles[i]);

        if (t > Epsilon && t < hit.Distance) {
            hit.Hit = true;
            hit.Distance = t;
            hit.Index = i;
            hit.IsSphere = isSphere;
        }
    }
}

void Traverse(Ray ray, inout HitInfo hit) {
    if (u_Nodes.length() == 0) return;

    const vec3 invDirection = 1.0 / mix(ray.Direction, vec3(1e-12), equal(ray.Direction, vec3(0.0)));

    if (IntersectBox(ray.Origin, invDirection, 0u, hit.Distance) == MaxDistance) return;

    uint stack[StackSize];
    float entry[StackSize];
    int size = 0;
    uint index = 0u;

    while (true) {
        const Node node = u_Nodes[index];

        if (node.Count == 0u) {
            uint near = node.First;
            uint far = node.First + 1u;
            float nearDistance = IntersectBox(ray.Origin, invDirection, near, hit.Distance);
            float farDistance = IntersectBox(ray.Origin, invDirection, far, hit.Distance);

            if (farDistance < nearDistance) {
                const uint tempIndex = near; near = far; far = tempIndex;
                const float tempDistance = nearDistance; nearDistance = farDistance; farDistance = tempDistance;
            }

            if (nearDistance < MaxDistance) {
                if (farDistance < MaxDistance) {
                    stack[size] = far;
                    entry[size] = farDistance;
                    ++size;
                }

                index = near;
                continue;
            }
        }

        else {
            IntersectLeaf(ray, node, hit);
        }

        do {
            if (size == 0) return;
            --size;
        } while (entry[size] >= hit.Distance);

        index = stack[size];
    }
}

HitInfo Intersect(Ray ray) {
    HitInfo hit;
    hit.Hit = false;
    hit.Distance = MaxDistance;

    Traverse(ray, hit);

    if (hit.Hit) {
        hit.Point = ray.Origin + ray.Direction * hit.Distance;

        if (hit.IsSphere) {
            const Sphere sphere = u_Spheres[hit.Index];
            hit.Normal = (hit.Point - sphere.Origin) / sphere.Radius;
            hit.Mat = u_Materials[uint(u_Triangles.length()) + hit.Index];
        }

        else {
            const Triangle tri = u_Triangles[hit.Index];
            hit.Normal = normalize(cross(tri.Edge1, tri.Edge2));
            hit.Mat = u_Materials[hit.Index];
        }

        if (dot(hit.Normal, ray.Direction) > 0.0) hit.Normal = -hit.Normal;
    }

    return hit;
}

vec3 SkyColor(vec3 direction) {
    const float t = 0.5 * (direction.y + 1.0);
    return mix(vec3(1.0), vec3(0.5, 0.7, 1.0), t);
}

void Scatter(inout Ray ray, HitInfo hit, inout uint seed) {
    const vec3 random = hit.Normal + RandomUnitVector(seed);
    const vec3 diffuse = dot(random, random) > 1e-8 ? normalize(random) : hit.Normal;
    const vec3 mirror = reflect(ray.Direction, hit.Normal);

    ray.Origin = hit.Point + hit.Normal * Epsilon;
    ray.Direction = normalize(mix(mirror, diffuse, hit.Mat.Roughness));
}

bool TraceRay(inout Ray ray, inout vec3 light, inout uint seed) {
    const HitInfo hit = Intersect(ray);

    if (!hit.Hit) {
        light += ray.Color * SkyColor(ray.Direction);
        return true;
    }

    ray.Color *= hit.Mat.Color;
    light += ray.Color * hit.Mat.Emission;
    Scatter(ray, hit, seed);

    return false;
}

void main() {
    const Ray cameraRay = ShootRay(v_Screen);
    const uvec2 pixel = uvec2(gl_FragCoord.xy);
    const uint index = pixel.y * uint(u_Width) + pixel.x;

    const HitInfo primary = Intersect(cameraRay);

    if (!primary.Hit) {
        u_Surfaces[index] = Surface(vec3(0.0), -1.0, vec3(0.0), 0.0, vec3(1.0));
        u_Lighting[index] = vec4(SkyColor(cameraRay.Direction), 1.0);
        return;
    }

    vec3 total = vec3(0.0);

    for (int i = 0; i < u_Samples; ++i) {
        uint seed = Hash(pixel.x + Hash(pixel.y + Hash(uint(i) + Hash(uint(u_Frame)))));

        Ray ray = cameraRay;
        Scatter(ray, primary, seed);

        for (int bounce = 0; bounce < u_Bounces; ++bounce) {
            if (TraceRay(ray, total, seed)) break;
        }
    }

    vec3 light = total / float(u_Samples) + primary.Mat.Emission;

    if (u_Frame > 0) light = mix(u_Accumulation[index].rgb, light, 1.0 / float(u_Frame + 1));
    u_Accumulation[index] = vec4(light, 1.0);

    const float filterAmount = primary.Mat.Emission > 0.0 ? 0.0 : primary.Mat.Roughness;

    u_Surfaces[index] = Surface(primary.Point, primary.Distance, primary.Normal, filterAmount, primary.Mat.Color);
    u_Lighting[index] = vec4(light, 1.0);
}
