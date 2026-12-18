#version 460 core

in vec2 v_Screen;

out vec4 FragColor;

struct Ray {
    vec3 Origin;
    vec3 Direction;
};

struct Camera {
    vec3 Position;
    vec3 Forward;
    vec3 Right;
    vec3 Up;
    float Aspect;
    float Scale;
};

uniform Camera u_Camera;

struct Material {
    vec3 Color;
    float Emission;
    float Roughness;
};

struct Triangle {
    vec4 A;
    vec4 Edge1;
    vec4 Edge2;
};

struct Sphere {
    vec3 Origin;
    float Radius;
};

struct Node {
    vec4 LeftMin;
    vec4 LeftMax;
    vec4 RightMin;
    vec4 RightMax;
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

layout(std430, binding = 4) buffer AccumulationBuffer {
    vec4 u_Accumulation[];
};

struct Instance {
    mat4 ToWorld;
    mat4 ToLocal;
    uint Root;
};

layout(std430, binding = 6) readonly buffer InstanceBuffer {
    Instance u_Instances[];
};

struct Emitter {
    uint Instance;
    uint Index;
    float Cdf;
    uint Material;
};

layout(std430, binding = 5) readonly buffer EmitterBuffer {
    Emitter u_Emitters[];
};

uniform int u_Width;
uniform int u_Frame;
uniform int u_Bounces;
uniform int u_Sky;
uniform int u_HasGeometry;
uniform int u_SphereMaterials;
uniform int u_TopRoot;
uniform int u_EmitterCount;
uniform float u_TotalPower;

Ray ShootRay(vec2 screen) {
    const vec3 direction = normalize(
        u_Camera.Forward +
        u_Camera.Right * (screen.x * u_Camera.Aspect * u_Camera.Scale) +
        u_Camera.Up * (screen.y * u_Camera.Scale)
    );

    return Ray(u_Camera.Position, direction);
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
    uint Instance;
    bool IsSphere;
};

float IntersectTriangle(Ray ray, Triangle tri) {
    const vec3 p = cross(ray.Direction, tri.Edge2.xyz);
    const float det = dot(tri.Edge1.xyz, p);
    if (abs(det) < 1e-8) return -1.0;

    const float invDet = 1.0 / det;
    const vec3 s = ray.Origin - tri.A.xyz;
    const float u = dot(s, p) * invDet;
    if (u < 0.0 || u > 1.0) return -1.0;

    const vec3 q = cross(s, tri.Edge1.xyz);
    const float v = dot(ray.Direction, q) * invDet;
    if (v < 0.0 || u + v > 1.0) return -1.0;

    return dot(tri.Edge2.xyz, q) * invDet;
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

const uint RefLeaf = 0x80000000u;
const uint RefSphere = 0x40000000u;
const uint RefCountShift = 26u;
const uint RefCountMask = 0xFu;
const uint RefIndexMask = 0x03FFFFFFu;

const uint SphereEmitter = 0xFFFFFFFFu;
const int StackSize = 64;

float BoxDistance(vec3 boxMin, vec3 boxMax, vec3 origin, vec3 invDirection, float closest) {
    const vec3 t0 = (boxMin - origin) * invDirection;
    const vec3 t1 = (boxMax - origin) * invDirection;

    const vec3 tMin = min(t0, t1);
    const vec3 tMax = max(t0, t1);

    const float near = max(max(tMin.x, tMin.y), max(tMin.z, 0.0));
    const float far = min(min(tMax.x, tMax.y), tMax.z);

    return near <= far && near < closest ? near : MaxDistance;
}

vec3 Inverse(vec3 direction) {
    return 1.0 / mix(direction, vec3(1e-12), equal(direction, vec3(0.0)));
}

bool Descend(vec3 origin, vec3 invDirection, float closest, inout uint ref, inout uint stack[StackSize], inout float entry[StackSize], inout int size) {
    const Node node = u_Nodes[ref];

    uint near = floatBitsToUint(node.LeftMin.w);
    uint far = floatBitsToUint(node.RightMin.w);
    float nearDistance = BoxDistance(node.LeftMin.xyz, node.LeftMax.xyz, origin, invDirection, closest);
    float farDistance = BoxDistance(node.RightMin.xyz, node.RightMax.xyz, origin, invDirection, closest);

    if (farDistance < nearDistance) {
        const uint tempRef = near; near = far; far = tempRef;
        const float tempDistance = nearDistance; nearDistance = farDistance; farDistance = tempDistance;
    }

    if (nearDistance >= MaxDistance) return false;

    if (farDistance < MaxDistance) {
        stack[size] = far;
        entry[size] = farDistance;
        ++size;
    }

    ref = near;
    return true;
}

void TraverseModel(Ray ray, uint instance, inout HitInfo hit, bool anyHit) {
    const vec3 invDirection = Inverse(ray.Direction);
    uint ref = u_Instances[instance].Root;

    uint stack[StackSize];
    float entry[StackSize];
    int size = 0;

    while (true) {
        if ((ref & RefLeaf) == 0u) {
            if (Descend(ray.Origin, invDirection, hit.Distance, ref, stack, entry, size)) continue;
        }

        else {
            const uint first = ref & RefIndexMask;
            const uint end = first + ((ref >> RefCountShift) & RefCountMask);

            for (uint i = first; i < end; ++i) {
                const float t = IntersectTriangle(ray, u_Triangles[i]);

                if (t > Epsilon && t < hit.Distance) {
                    hit.Hit = true;
                    hit.Distance = t;
                    hit.Index = i;
                    hit.Instance = instance;
                    hit.IsSphere = false;
                }
            }

            if (anyHit && hit.Hit) return;
        }

        do {
            if (size == 0) return;
            --size;
        } while (entry[size] >= hit.Distance);

        ref = stack[size];
    }
}

void Traverse(Ray ray, inout HitInfo hit, bool anyHit) {
    if (u_HasGeometry == 0) return;

    const vec3 invDirection = Inverse(ray.Direction);

    uint stack[StackSize];
    float entry[StackSize];
    int size = 0;
    uint ref = uint(u_TopRoot);

    while (true) {
        if ((ref & RefLeaf) == 0u) {
            if (Descend(ray.Origin, invDirection, hit.Distance, ref, stack, entry, size)) continue;
        }

        else {
            const bool isSphere = (ref & RefSphere) != 0u;
            const uint first = ref & RefIndexMask;
            const uint end = first + ((ref >> RefCountShift) & RefCountMask);

            for (uint i = first; i < end; ++i) {
                if (isSphere) {
                    const float t = IntersectSphere(ray, u_Spheres[i]);

                    if (t > Epsilon && t < hit.Distance) {
                        hit.Hit = true;
                        hit.Distance = t;
                        hit.Index = i;
                        hit.IsSphere = true;
                    }
                }

                else {
                    const mat4 toLocal = u_Instances[i].ToLocal;
                    const Ray local = Ray((toLocal * vec4(ray.Origin, 1.0)).xyz, mat3(toLocal) * ray.Direction);
                    TraverseModel(local, i, hit, anyHit);
                }

                if (anyHit && hit.Hit) return;
            }
        }

        do {
            if (size == 0) return;
            --size;
        } while (entry[size] >= hit.Distance);

        ref = stack[size];
    }
}

vec3 WorldNormal(uint instance, vec3 normal) {
    return normalize(transpose(mat3(u_Instances[instance].ToLocal)) * normal);
}

HitInfo Intersect(Ray ray) {
    HitInfo hit;
    hit.Hit = false;
    hit.Distance = MaxDistance;

    Traverse(ray, hit, false);

    if (hit.Hit) {
        hit.Point = ray.Origin + ray.Direction * hit.Distance;

        if (hit.IsSphere) {
            const Sphere sphere = u_Spheres[hit.Index];
            hit.Normal = (hit.Point - sphere.Origin) / sphere.Radius;
            hit.Mat = u_Materials[uint(u_SphereMaterials) + hit.Index];
        }

        else {
            const Triangle tri = u_Triangles[hit.Index];

            hit.Normal = WorldNormal(hit.Instance, cross(tri.Edge1.xyz, tri.Edge2.xyz));
            hit.Mat = u_Materials[floatBitsToUint(tri.A.w)];
        }

        if (dot(hit.Normal, ray.Direction) > 0.0) hit.Normal = -hit.Normal;
    }

    return hit;
}

vec3 SkyColor(vec3 direction) {
    if (u_Sky == 0) return vec3(0.0);

    const float t = 0.5 * (direction.y + 1.0);
    return mix(vec3(1.0), vec3(0.5, 0.7, 1.0), t);
}

float PowerHeuristic(float a, float b) {
    return a * a / (a * a + b * b);
}

float ConeSize(vec3 point, Sphere sphere) {
    const vec3 toCenter = sphere.Origin - point;
    const float sin2 = sphere.Radius * sphere.Radius / dot(toCenter, toCenter);
    if (sin2 >= 1.0) return 0.0;

    return sin2 / (1.0 + sqrt(1.0 - sin2));
}

float PowerDensity(Material material) {
    return material.Emission * dot(material.Color, vec3(0.2126, 0.7152, 0.0722)) / u_TotalPower;
}

float SphereLightPdf(vec3 point, Sphere sphere, Material material) {
    const float cone = ConeSize(point, sphere);
    const float chance = PowerDensity(material) * 4.0 * Pi * sphere.Radius * sphere.Radius;
    return cone > 0.0 ? chance / (2.0 * Pi * cone) : 0.0;
}

float TriangleLightPdf(vec3 normal, vec3 direction, float distance, Material material) {
    return 2.0 * PowerDensity(material) * distance * distance / max(abs(dot(normal, direction)), 1e-8);
}

vec3 SampleLight(vec3 origin, vec3 normal, inout uint seed) {
    const int count = u_EmitterCount;
    if (count == 0) return vec3(0.0);

    // binary search the cumulative power
    const float pick = RandomFloat(seed);
    int low = 0, high = count - 1;

    while (low < high) {
        const int middle = (low + high) / 2;
        if (u_Emitters[middle].Cdf < pick) low = middle + 1;
        else high = middle;
    }

    const Emitter emitter = u_Emitters[low];
    const uint instance = emitter.Instance;
    const bool isSphere = instance == SphereEmitter;
    const uint index = emitter.Index;
    const Material material = u_Materials[emitter.Material];

    Ray shadow = Ray(origin, vec3(0.0));
    float distance, lightPdf;

    if (isSphere) {
        const Sphere sphere = u_Spheres[index];

        const float cone = ConeSize(origin, sphere);
        if (cone <= 0.0) return vec3(0.0);

        const float cosTheta = 1.0 - RandomFloat(seed) * cone;
        const float sinTheta = sqrt(max(0.0, 1.0 - cosTheta * cosTheta));
        const float phi = 2.0 * Pi * RandomFloat(seed);

        const vec3 w = normalize(sphere.Origin - origin);
        const vec3 u = normalize(cross(abs(w.x) > 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), w));
        const vec3 v = cross(w, u);

        shadow.Direction = (u * cos(phi) + v * sin(phi)) * sinTheta + w * cosTheta;
        distance = IntersectSphere(shadow, sphere);
        lightPdf = SphereLightPdf(origin, sphere, material);
    }

    else {
        const Triangle tri = u_Triangles[index];

        const float root = sqrt(RandomFloat(seed));
        const float v = RandomFloat(seed) * root;
        const vec3 point = tri.A.xyz + tri.Edge1.xyz * (1.0 - root) + tri.Edge2.xyz * v;
        const vec3 offset = (u_Instances[instance].ToWorld * vec4(point, 1.0)).xyz - origin;

        distance = length(offset);
        if (distance <= Epsilon) return vec3(0.0);

        shadow.Direction = offset / distance;
        lightPdf = TriangleLightPdf(WorldNormal(instance, cross(tri.Edge1.xyz, tri.Edge2.xyz)), shadow.Direction, distance, material);
    }

    const float cosine = dot(normal, shadow.Direction);
    if (cosine <= 0.0 || distance <= Epsilon || lightPdf <= 0.0) return vec3(0.0);

    HitInfo blocker;
    blocker.Hit = false;
    blocker.Distance = distance - Epsilon;
    Traverse(shadow, blocker, true);
    if (blocker.Hit) return vec3(0.0);

    const float bsdfPdf = cosine / Pi;
    const vec3 emitted = material.Color * material.Emission;

    return emitted * (cosine / Pi) * PowerHeuristic(lightPdf, bsdfPdf) / lightPdf;
}

vec3 TracePath(Ray ray, HitInfo hit, inout uint seed) {
    vec3 light = vec3(hit.Mat.Emission);
    vec3 throughput = vec3(1.0);

    for (int bounce = 0; bounce < u_Bounces; ++bounce) {
        const bool diffuse = hit.Mat.Roughness >= 1.0 || RandomFloat(seed) < hit.Mat.Roughness;
        const vec3 origin = hit.Point + hit.Normal * Epsilon;

        vec3 direction;
        float bsdfPdf = 0.0;

        if (diffuse) {
            light += throughput * SampleLight(origin, hit.Normal, seed);

            const vec3 random = hit.Normal + RandomUnitVector(seed);
            direction = dot(random, random) > 1e-8 ? normalize(random) : hit.Normal;
            bsdfPdf = max(dot(hit.Normal, direction), 0.0) / Pi;
        }

        else {
            direction = reflect(ray.Direction, hit.Normal);
        }

        ray.Origin = origin;
        ray.Direction = direction;
        hit = Intersect(ray);

        if (!hit.Hit) {
            light += throughput * SkyColor(ray.Direction);
            break;
        }

        throughput *= hit.Mat.Color;

        if (hit.Mat.Emission > 0.0) {
            float weight = 1.0;

            if (bsdfPdf > 0.0 && PowerDensity(hit.Mat) > 0.0) {
                const float lightPdf = hit.IsSphere
                    ? SphereLightPdf(origin, u_Spheres[hit.Index], hit.Mat)
                    : TriangleLightPdf(hit.Normal, direction, hit.Distance, hit.Mat);
                weight = PowerHeuristic(bsdfPdf, lightPdf);
            }

            light += throughput * hit.Mat.Emission * weight;
        }

        if (bounce >= 1) {
            const float survive = clamp(max(throughput.r, max(throughput.g, throughput.b)), 0.1, 1.0);
            if (RandomFloat(seed) >= survive) break;

            throughput /= survive;
        }
    }

    return light;
}

void main() {
    const Ray cameraRay = ShootRay(v_Screen);
    const uvec2 pixel = uvec2(gl_FragCoord.xy);
    const uint index = pixel.y * uint(u_Width) + pixel.x;

    const HitInfo primary = Intersect(cameraRay);

    vec3 color;

    if (primary.Hit) {
        uint seed = Hash(pixel.x + Hash(pixel.y + Hash(uint(u_Frame))));

        color = primary.Mat.Color * TracePath(cameraRay, primary, seed);
        if (u_Frame > 0) color = mix(u_Accumulation[index].rgb, color, 1.0 / float(u_Frame + 1));
    }

    else {
        color = SkyColor(cameraRay.Direction);
    }

    u_Accumulation[index] = vec4(color, 1.0);
    FragColor = vec4(color, 1.0);
}
