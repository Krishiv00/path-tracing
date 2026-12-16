#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "GLIM/System/Clock.hpp"

#include "Render.hpp"

#pragma region Rasterization

static void BuildUnitSphere(gl::VertexArray& mesh) {
    constexpr int Stacks = 16, Slices = 32;
    constexpr float Pi = 3.14159265f;

    for (int i = 0; i <= Stacks; ++i) {
        const float theta = Pi * i / Stacks;

        for (int j = 0; j <= Slices; ++j) {
            const float phi = 2.f * Pi * j / Slices;

            mesh.Append(gl::Vector3f(
                std::sin(theta) * std::cos(phi),
                std::cos(theta),
                std::sin(theta) * std::sin(phi)
            ));
        }
    }

    for (int i = 0; i < Stacks; ++i) {
        for (int j = 0; j < Slices; ++j) {
            const int a = i * (Slices + 1) + j;
            const int b = a + Slices + 1;

            if (i != 0) mesh.AppendIndices(a, a + 1, b + 1);
            if (i != Stacks - 1) mesh.AppendIndices(a, b + 1, b);
        }
    }
}

struct GpuLight {
    gl::Vector3f Position; float Size;
    gl::Vector3f Color; float _pad0;
    gl::Vector3f Direction; float _pad1;
};

static_assert(sizeof(GpuLight) % 16 == 0);

bool Rasterizer::LoadScene(const Scene& scene) {
    if (!m_Shader.LoadFromFile(
        "Resources/Shaders/raster/base.vert",
        "Resources/Shaders/raster/base.frag"
    )) return false;

    if (!m_SphereShader.LoadFromFile(
        "Resources/Shaders/raster/sphere.vert",
        "Resources/Shaders/raster/base.frag"
    )) return false;

    if (!m_SkyShader.LoadFromFile(
        "Resources/Shaders/raster/sky.vert",
        "Resources/Shaders/raster/sky.frag"
    )) return false;

    UpdateScene(scene);

    return true;
}

void Rasterizer::UpdateScene(const Scene& scene) {
    // triangles
    m_Vertices = gl::VertexArray(gl::PrimitiveType::Triangles);
    m_Vertices.SetUsage(gl::BufferUsage::Static);

    m_Vertices.PushLayout<float>(3); // a_Position
    m_Vertices.PushLayout<float>(3); // a_Normal
    m_Vertices.PushLayout<float>(3); // a_Color

    std::vector<GpuLight> lights;

    for (const auto& model : scene.Models) {
        gl::Vector3f center, color, direction;
        float area = 0.f;

        for (const auto& tri : model.Triangles) {
            const gl::Vector3f edge1 = tri.B - tri.A;
            const gl::Vector3f edge2 = tri.C - tri.A;
            const gl::Vector3f cross = edge1.Cross(edge2);
            const gl::Vector3f normal = cross.Normalize();

            const bool isLight = tri.Mat.Emission > 0.f;
            const gl::Vector3f surface = isLight ? tri.Mat.Color * tri.Mat.Emission : tri.Mat.Color;

            m_Vertices.Append(
                tri.A, normal, surface,
                tri.B, normal, surface,
                tri.C, normal, surface
            );

            if (!isLight) continue;

            const float triArea = 0.5f * std::sqrt(cross.LengthSquared());

            center += (tri.A + tri.B + tri.C) * (triArea / 3.f);
            color += surface * triArea;
            direction += cross * 0.5f;
            area += triArea;
        }

        if (area <= 0.f) continue;

        constexpr float Pi = 3.14159265f;
        constexpr float TriangleLightBoost = 3.f;
        const float facing = std::sqrt(direction.LengthSquared());
        const bool flat = facing > 0.9f * area;

        lights.push_back({
            center * (1.f / area), TriangleLightBoost * area / (flat ? Pi : 4.f * Pi),
            color * (1.f / area), 0.f,
            flat ? direction * (1.f / facing) : gl::Vector3f(), 0.f
        });
    }

    // spheres
    m_Spheres = gl::VertexArray(gl::PrimitiveType::Triangles);
    m_Spheres.SetUsage(gl::BufferUsage::Static);

    m_Spheres.PushLayout<float>(3); // a_Position

    m_Spheres.PushInstanceLayout<float>(3); // a_Origin
    m_Spheres.PushInstanceLayout<float>(1); // a_Radius
    m_Spheres.PushInstanceLayout<float>(3); // a_Color

    BuildUnitSphere(m_Spheres);

    for (const auto& sphere : scene.Spheres) {
        const bool isLight = sphere.Mat.Emission > 0.f;
        const gl::Vector3f color = isLight ? sphere.Mat.Color * sphere.Mat.Emission : sphere.Mat.Color;

        m_Spheres.AppendInstance(sphere.Origin, sphere.Radius, color);

        if (isLight) lights.push_back({sphere.Origin, sphere.Radius * sphere.Radius, color, 0.f, gl::Vector3f(), 0.f});
    }

    m_LightCount = static_cast<int>(lights.size());

    if (lights.empty()) lights.push_back({});

    m_LightBuffer.Upload(lights);
}

void Rasterizer::Render(const gl::Camera3D camera) {
    m_SkyShader.SetUniform<glm::mat4>("u_InverseCamera", glm::inverse(camera.GetVP()));
    m_SkyShader.SetUniform<gl::Vector3f>("u_CameraPosition", camera.GetPosition());

    glDepthMask(GL_FALSE);
    m_Sky.DrawEmpty(3);
    glDepthMask(GL_TRUE);

    m_LightBuffer.Bind();

    if (m_Vertices.GetVertexCount() > 0) {
        m_Shader.SetUniform("u_Camera", camera);
        m_Shader.SetUniform<int>("u_LightCount", m_LightCount);
        m_Vertices.Draw();
    }

    if (m_Spheres.GetInstanceCount() > 0) {
        m_SphereShader.SetUniform("u_Camera", camera);
        m_SphereShader.SetUniform<int>("u_LightCount", m_LightCount);
        m_Spheres.DrawInstanced();
    }
}

#pragma region Path Tracing

struct GpuMaterial {
    gl::Vector3f Color; float Emission;
    float Roughness; float LightChance; float _pad0[2];
};

struct GpuTriangle {
    gl::Vector3f A; float _pad0;
    gl::Vector3f Edge1; float _pad1;
    gl::Vector3f Edge2; float _pad2;
};

struct GpuSphere {
    gl::Vector3f Origin; float Radius;
};

struct GpuEmitter {
    std::uint32_t Index;
    float Cdf;
};

struct GpuNode {
    gl::Vector3f Min; std::uint32_t First;
    gl::Vector3f Max; std::uint32_t Count;
};

static_assert(sizeof(GpuMaterial) % 16 == 0);
static_assert(sizeof(GpuTriangle) % 16 == 0);
static_assert(sizeof(GpuSphere) % 16 == 0);
static_assert(sizeof(GpuNode) % 16 == 0);

constexpr std::uint32_t SphereFlag = 0x80000000u;
constexpr int BinCount = 16;
constexpr int MaxSahDepth = 32;
constexpr std::uint32_t MaxLeafSize = 8;
constexpr float TraversalCost = 1.f;
constexpr float BoundsPadding = 1e-4f;

struct Bounds {
    gl::Vector3f Min{1e30f, 1e30f, 1e30f};
    gl::Vector3f Max{-1e30f, -1e30f, -1e30f};

    void Grow(const gl::Vector3f& p) {
        Min = {std::min(Min.x, p.x), std::min(Min.y, p.y), std::min(Min.z, p.z)};
        Max = {std::max(Max.x, p.x), std::max(Max.y, p.y), std::max(Max.z, p.z)};
    }

    void Grow(const Bounds& other) {
        Min = {std::min(Min.x, other.Min.x), std::min(Min.y, other.Min.y), std::min(Min.z, other.Min.z)};
        Max = {std::max(Max.x, other.Max.x), std::max(Max.y, other.Max.y), std::max(Max.z, other.Max.z)};
    }

    [[nodiscard]]
    float Area() const {
        const gl::Vector3f e = Max - Min;
        return e.x * e.y + e.y * e.z + e.z * e.x;
    }
};

struct BvhPrimitive {
    Bounds Box;
    gl::Vector3f Center;
    std::uint32_t Index;
    bool IsSphere;
};

static float Axis(const gl::Vector3f& v, int axis) {
    return axis == 0 ? v.x : axis == 1 ? v.y : v.z;
}

struct BvhBuilder {
    std::vector<BvhPrimitive>& Primitives;
    std::vector<GpuNode> Nodes{};

    std::uint32_t TriangleCount = 0, SphereCount = 0;

    // stats
    std::uint32_t LeafCount = 0, LargestLeaf = 0;
    int Depth = 0;

    void Build(std::uint32_t node, std::uint32_t first, std::uint32_t count, int depth) {
        const auto begin = Primitives.begin() + first;
        const auto end = begin + count;

        Bounds box, centers;
        for (auto it = begin; it != end; ++it) {
            box.Grow(it->Box);
            centers.Grow(it->Center);
        }

        Nodes[node].Min = box.Min;
        Nodes[node].Max = box.Max;
        Depth = std::max(Depth, depth);

        // find the cheapest binned SAH split
        int bestAxis = -1, bestBin = 0;
        float bestCost = 1e30f;

        auto binOf = [&centers](const BvhPrimitive& prim, int axis) {
            const float min = Axis(centers.Min, axis);
            const float scale = BinCount / (Axis(centers.Max, axis) - min);
            return std::min(BinCount - 1, static_cast<int>((Axis(prim.Center, axis) - min) * scale));
            };

        for (int axis = 0; axis < 3 && count > 1 && depth < MaxSahDepth; ++axis) {
            if (Axis(centers.Max, axis) - Axis(centers.Min, axis) < 1e-6f) continue;

            struct Bin {
                Bounds Box; std::uint32_t Count = 0;
            } bins[BinCount];

            for (auto it = begin; it != end; ++it) {
                Bin& bin = bins[binOf(*it, axis)];
                bin.Box.Grow(it->Box);
                ++bin.Count;
            }

            float rightCost[BinCount]{};
            Bounds right;
            std::uint32_t rightCount = 0;

            for (int i = BinCount - 1; i > 0; --i) {
                right.Grow(bins[i].Box);
                rightCount += bins[i].Count;
                rightCost[i] = rightCount ? right.Area() * rightCount : 0.f;
            }

            Bounds left;
            std::uint32_t leftCount = 0;

            for (int i = 1; i < BinCount; ++i) {
                left.Grow(bins[i - 1].Box);
                leftCount += bins[i - 1].Count;

                if (leftCount == 0 || leftCount == count) continue;

                const float cost = left.Area() * leftCount + rightCost[i];
                if (cost < bestCost) {
                    bestCost = cost;
                    bestAxis = axis;
                    bestBin = i;
                }
            }
        }

        // leaf or split
        const bool splitPays = bestAxis >= 0 && TraversalCost + bestCost / box.Area() < count;

        auto middle = begin;

        if (count <= MaxLeafSize && !splitPays) {
            middle = std::partition(begin, end, [](const BvhPrimitive& p) { return !p.IsSphere; });

            if (middle == begin || middle == end) {
                const bool isSphere = begin->IsSphere;
                std::uint32_t& emitted = isSphere ? SphereCount : TriangleCount;

                Nodes[node].First = emitted;
                Nodes[node].Count = count | (isSphere ? SphereFlag : 0u);
                emitted += count;

                ++LeafCount;
                LargestLeaf = std::max(LargestLeaf, count);
                return;
            }
        }

        else if (bestAxis >= 0) {
            middle = std::partition(begin, end, [&](const BvhPrimitive& p) { return binOf(p, bestAxis) < bestBin; });
        }

        else {
            const gl::Vector3f e = centers.Max - centers.Min;
            const int axis = e.x > e.y && e.x > e.z ? 0 : e.y > e.z ? 1 : 2;

            middle = begin + count / 2;
            std::nth_element(begin, middle, end, [axis](const BvhPrimitive& a, const BvhPrimitive& b) {
                return Axis(a.Center, axis) < Axis(b.Center, axis);
                });
        }

        const std::uint32_t leftSize = static_cast<std::uint32_t>(middle - begin);
        const std::uint32_t child = static_cast<std::uint32_t>(Nodes.size());

        Nodes.resize(Nodes.size() + 2); // sort siblings next to each other
        Nodes[node].First = child;
        Nodes[node].Count = 0;

        Build(child, first, leftSize, depth + 1);
        Build(child + 1, first + leftSize, count - leftSize, depth + 1);
    }

    // expected cost of a random ray
    [[nodiscard]]
    float SahCost() const {
        auto area = [](const GpuNode& n) { return Bounds{n.Min, n.Max}.Area(); };

        float cost = 0.f;
        for (const GpuNode& node : Nodes) {
            const std::uint32_t count = node.Count & ~SphereFlag;
            cost += area(node) * (count ? count : TraversalCost);
        }

        return cost / area(Nodes[0]);
    }
};

static std::vector<GpuNode> BuildBvh(std::vector<Triangle>& triangles, std::vector<Sphere>& spheres, bool log) {
    gl::Clock clock;

    std::vector<BvhPrimitive> primitives;
    primitives.reserve(triangles.size() + spheres.size());

    auto add = [&primitives](Bounds box, std::uint32_t index, bool isSphere) {
        const gl::Vector3f pad{BoundsPadding, BoundsPadding, BoundsPadding};
        box.Min -= pad;
        box.Max += pad;

        primitives.push_back({box, (box.Min + box.Max) * 0.5f, index, isSphere});
        };

    for (std::uint32_t i = 0; i < triangles.size(); ++i) {
        Bounds box;
        box.Grow(triangles[i].A);
        box.Grow(triangles[i].B);
        box.Grow(triangles[i].C);

        add(box, i, false);
    }

    for (std::uint32_t i = 0; i < spheres.size(); ++i) {
        const float r = spheres[i].Radius;
        const gl::Vector3f extent{r, r, r};

        add({spheres[i].Origin - extent, spheres[i].Origin + extent}, i, true);
    }

    if (primitives.empty()) return {};

    BvhBuilder builder{primitives};
    builder.Nodes.reserve(primitives.size() * 2);
    builder.Nodes.resize(1);
    builder.Build(0, 0, static_cast<std::uint32_t>(primitives.size()), 0);

    std::vector<Triangle> orderedTriangles;
    std::vector<Sphere> orderedSpheres;
    orderedTriangles.reserve(triangles.size());
    orderedSpheres.reserve(spheres.size());

    for (const BvhPrimitive& prim : primitives) {
        if (prim.IsSphere) orderedSpheres.push_back(spheres[prim.Index]);
        else orderedTriangles.push_back(triangles[prim.Index]);
    }

    triangles = std::move(orderedTriangles);
    spheres = std::move(orderedSpheres);

    const float milliseconds = clock.GetElapsedTime() * 1000.f;

    if (!log) return std::move(builder.Nodes);

    std::printf(
        "[BVH] %zu triangles, %zu spheres | built in %.2f ms\n"
        "[BVH] %zu nodes, %u leaves | depth %d | prims per leaf: %.2f avg, %u max\n"
        "[BVH] SAH cost %.2f (brute force %zu)\n",
        triangles.size(), spheres.size(), milliseconds,
        builder.Nodes.size(), builder.LeafCount, builder.Depth,
        static_cast<float>(primitives.size()) / builder.LeafCount, builder.LargestLeaf,
        builder.SahCost(), primitives.size()
    );
    std::fflush(stdout);

    return std::move(builder.Nodes);
}

bool PathTracer::LoadScene(const Scene& scene) {
    if (!m_Shader.LoadFromFile(
        "Resources/Shaders/path/base.vert",
        "Resources/Shaders/path/base.frag"
    )) return false;

    if (!m_PresentShader.LoadFromFile(
        "Resources/Shaders/path/base.vert",
        "Resources/Shaders/path/present.frag"
    )) return false;

    if (!m_DenoiseShader.LoadFromFile("Resources/Shaders/path/denoise.comp")) return false;

    m_Vertices = gl::VertexArray(gl::PrimitiveType::Triangles);

    UpdateScene(scene);

    return true;
}

void PathTracer::UpdateScene(const Scene& scene) {
    std::vector<Triangle> triangles;

    for (const auto& model : scene.Models) {
        triangles.insert(triangles.end(), model.Triangles.begin(), model.Triangles.end());
    }

    std::vector<Sphere> spheres = scene.Spheres;

    const std::vector<GpuNode> nodes = BuildBvh(triangles, spheres, m_NodeBuffer.GetSize() == 0);

    std::vector<GpuTriangle> gpuTriangles;
    std::vector<GpuSphere> gpuSpheres;
    std::vector<GpuMaterial> materials; // all triangles first, then all spheres

    gpuTriangles.reserve(triangles.size());
    gpuSpheres.reserve(spheres.size());
    materials.reserve(triangles.size() + spheres.size());

    for (const auto& tri : triangles) {
        gpuTriangles.push_back({tri.A, 0.f, tri.B - tri.A, 0.f, tri.C - tri.A, 0.f});
        materials.push_back({tri.Mat.Color, tri.Mat.Emission, tri.Mat.Roughness});
    }

    for (const auto& sphere : spheres) {
        gpuSpheres.push_back({sphere.Origin, sphere.Radius});
        materials.push_back({sphere.Mat.Color, sphere.Mat.Emission, sphere.Mat.Roughness});
    }

    // lights are picked in proportion to the power they give off
    std::vector<GpuEmitter> emitters;
    float totalPower = 0.f;

    auto addEmitter = [&](std::uint32_t material, std::uint32_t index, float area) {
        const GpuMaterial& mat = materials[material];
        const float luminance = 0.2126f * mat.Color.x + 0.7152f * mat.Color.y + 0.0722f * mat.Color.z;
        const float power = mat.Emission * luminance * area;
        if (power <= 0.f) return;

        materials[material].LightChance = power;
        totalPower += power;
        emitters.push_back({index, totalPower});
        };

    const std::uint32_t triangleCount = static_cast<std::uint32_t>(triangles.size());

    for (std::uint32_t i = 0; i < triangleCount; ++i) {
        const float area = 0.5f * std::sqrt(gpuTriangles[i].Edge1.Cross(gpuTriangles[i].Edge2).LengthSquared());
        addEmitter(i, i, 2.f * area);
    }

    for (std::uint32_t i = 0; i < spheres.size(); ++i) {
        constexpr float Pi = 3.14159265f;
        addEmitter(triangleCount + i, i | SphereFlag, 4.f * Pi * spheres[i].Radius * spheres[i].Radius);
    }

    for (GpuEmitter& emitter : emitters) emitter.Cdf /= totalPower;
    for (GpuMaterial& material : materials) {
        if (material.LightChance > 0.f) material.LightChance /= totalPower;
    }

    m_NodeBuffer.Upload(nodes);
    m_TriangleBuffer.Upload(gpuTriangles);
    m_SphereBuffer.Upload(gpuSpheres);
    m_MaterialBuffer.Upload(materials);
    m_EmitterBuffer.Upload(emitters);

    m_StillClock.Restart(); // restart accumulation
}

void PathTracer::resizeBuffers(int width, int height) {
    m_Width = width;
    m_Height = height;
    m_Frame = 0;

    const std::size_t pixels = static_cast<std::size_t>(width) * height;

    m_SurfaceBuffer.Allocate(pixels * 48); // sizeof(Surface) in the shaders

    for (auto& buffer : m_LightingBuffers) {
        buffer.Allocate(pixels * 16);
    }

    m_AccumulationBuffer.Allocate(pixels * 16);
}

void PathTracer::Render(const gl::Camera3D camera) {
    constexpr int DenoisePasses = 3;
    constexpr int StillBounces = 4, MovingBounces = 2;
    constexpr float SettleTime = 0.5f;

    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);

    const int width = viewport[2], height = viewport[3];
    if (width <= 0 || height <= 0) return; // minimized

    if (width != m_Width || height != m_Height) resizeBuffers(width, height);

    if (
        camera.GetPosition() != m_LastPosition ||
        camera.GetForward() != m_LastForward ||
        camera.GetFov() != m_LastFov
    ) {
        m_LastPosition = camera.GetPosition();
        m_LastForward = camera.GetForward();
        m_LastFov = camera.GetFov();
        m_StillClock.Restart();
    }

    const bool moving = m_StillClock.GetElapsedTime() < SettleTime;
    if (moving) m_Frame = 0;

    auto bindLighting = [this](int source) {
        m_LightingBuffers[source].SetBinding(5);
        m_LightingBuffers[1 - source].SetBinding(6);
        m_LightingBuffers[0].Bind();
        m_LightingBuffers[1].Bind();
        };

    m_Shader.SetUniform<gl::Vector3f>("u_Camera.Position", camera.GetPosition());
    m_Shader.SetUniform<gl::Vector3f>("u_Camera.Forward", camera.GetForward());
    m_Shader.SetUniform<gl::Vector3f>("u_Camera.Right", camera.GetRight());
    m_Shader.SetUniform<gl::Vector3f>("u_Camera.Up", camera.GetUp());
    m_Shader.SetUniform<float>("u_Camera.Aspect", camera.GetAspect());
    m_Shader.SetUniform<float>("u_Camera.Fov", camera.GetFov());

    m_TriangleBuffer.Bind();
    m_SphereBuffer.Bind();
    m_NodeBuffer.Bind();
    m_MaterialBuffer.Bind();
    m_EmitterBuffer.Bind();
    m_SurfaceBuffer.Bind();
    m_AccumulationBuffer.Bind();

    m_Shader.SetUniform<int>("u_Frame", m_Frame);
    m_Shader.SetUniform<int>("u_Bounces", moving ? MovingBounces : StillBounces);
    m_Shader.SetUniform<int>("u_Width", width);

    int source = 0;
    bindLighting(source);

    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    m_Vertices.DrawEmpty(3);
    glDepthMask(GL_TRUE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    gl::Barrier(gl::BarrierType::Storage);

    if (m_Denoise && !moving) {
        m_DenoiseShader.SetUniform<int>("u_Size", width, height);

        for (int pass = 0; pass < DenoisePasses; ++pass) {
            bindLighting(source);

            m_DenoiseShader.SetUniform<int>("u_Step", 1 << pass);
            m_DenoiseShader.DispatchThreads(width, height);
            gl::Barrier(gl::BarrierType::Storage);

            source = 1 - source;
        }
    }

    bindLighting(source);

    m_PresentShader.SetUniform<int>("u_Width", width);
    m_Vertices.DrawEmpty(3);

    gl::Barrier(gl::BarrierType::Storage);

    if (!moving) ++m_Frame;
}
