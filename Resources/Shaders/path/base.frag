#version 460 core

out vec4 FragColor;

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
};

struct Triangle {
    vec3 A;
    vec3 B;
    vec3 C;
    Material Mat;
};

struct Sphere {
    vec3 Origin;
    float Radius;
    Material Mat;
};

layout(std430, binding = 0) readonly buffer TriangleBuffer {
    Triangle u_Triangles[];
};

layout(std430, binding = 1) readonly buffer SphereBuffer {
    Sphere u_Spheres[];
};

Ray ShootRay(vec2 screen) {
    const float scale = tan(u_Camera.Fov * 0.5);

    const vec3 direction = normalize(
        u_Camera.Forward +
        u_Camera.Right * (screen.x * u_Camera.Aspect * scale) +
        u_Camera.Up * (screen.y * scale)
    );

    return Ray(u_Camera.Position, direction, vec3(1.0));
}

const int NumRaysPerPixel = 1;
const int NumBounces = 1;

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
};

float IntersectTriangle(Ray ray, Triangle tri) {
    const vec3 edge1 = tri.B - tri.A;
    const vec3 edge2 = tri.C - tri.A;

    const vec3 p = cross(ray.Direction, edge2);
    const float det = dot(edge1, p);
    if (abs(det) < 1e-8) return -1.0;

    const float invDet = 1.0 / det;
    const vec3 s = ray.Origin - tri.A;
    const float u = dot(s, p) * invDet;
    if (u < 0.0 || u > 1.0) return -1.0;

    const vec3 q = cross(s, edge1);
    const float v = dot(ray.Direction, q) * invDet;
    if (v < 0.0 || u + v > 1.0) return -1.0;

    return dot(edge2, q) * invDet;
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

HitInfo Intersect(Ray ray) {
    HitInfo hit;
    hit.Hit = false;
    hit.Distance = MaxDistance;

    for (int i = 0; i < u_Triangles.length(); ++i) {
        const Triangle tri = u_Triangles[i];
        const float t = IntersectTriangle(ray, tri);

        if (t > Epsilon && t < hit.Distance) {
            hit.Hit = true;
            hit.Distance = t;
            hit.Normal = normalize(cross(tri.B - tri.A, tri.C - tri.A));
            hit.Mat = tri.Mat;
        }
    }

    for (int i = 0; i < u_Spheres.length(); ++i) {
        const Sphere sphere = u_Spheres[i];
        const float t = IntersectSphere(ray, sphere);

        if (t > Epsilon && t < hit.Distance) {
            hit.Hit = true;
            hit.Distance = t;
            hit.Normal = (ray.Origin + ray.Direction * t - sphere.Origin) / sphere.Radius;
            hit.Mat = sphere.Mat;
        }
    }

    if (hit.Hit) {
        hit.Point = ray.Origin + ray.Direction * hit.Distance;
        if (dot(hit.Normal, ray.Direction) > 0.0) hit.Normal = -hit.Normal;
    }

    return hit;
}

vec3 SkyColor(vec3 direction) {
    const float t = 0.5 * (direction.y + 1.0);
    return mix(vec3(1.0), vec3(0.5, 0.7, 1.0), t);
}

bool TraceRay(inout Ray ray, inout uint seed) {
    const HitInfo hit = Intersect(ray);

    if (!hit.Hit) return true;

    ray.Color *= hit.Mat.Color;

    // diffuse bounce
    const vec3 direction = hit.Normal + RandomUnitVector(seed);

    ray.Origin = hit.Point + hit.Normal * Epsilon;
    ray.Direction = dot(direction, direction) > 1e-8 ? normalize(direction) : hit.Normal;

    return false;
}

void main() {
    const Ray cameraRay = ShootRay(v_Screen);
    const uvec2 pixel = uvec2(gl_FragCoord.xy);

    vec3 total = vec3(0.0);

    for (int i = 0; i < NumRaysPerPixel; ++i) {
        uint seed = Hash(pixel.x + Hash(pixel.y + Hash(uint(i))));

        Ray ray = cameraRay;

        for (int bounce = 0; bounce <= NumBounces; ++bounce) {
            if (TraceRay(ray, seed)) {
                total += ray.Color * SkyColor(ray.Direction);
                break;
            }
        }
    }

    FragColor = vec4(total / float(NumRaysPerPixel), 1.0);
}
