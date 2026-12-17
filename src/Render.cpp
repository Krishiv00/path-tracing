#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>

#include "Bvh.hpp"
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

static gl::Vector3f FaceNormal(const Triangle& tri) {
    const gl::Vector3f cross = (tri.B - tri.A).Cross(tri.C - tri.A);
    const float lengthSquared = cross.LengthSquared();

    return lengthSquared > 0.f ? cross * (1.f / std::sqrt(lengthSquared)) : gl::Vector3f(0.f, 1.f, 0.f);
}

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

    m_Spheres = gl::VertexArray(gl::PrimitiveType::Triangles);
    m_Spheres.SetUsage(gl::BufferUsage::Static);

    m_Spheres.PushLayout<float>(3); // a_Position

    m_Spheres.PushInstanceLayout<float>(3); // a_Origin
    m_Spheres.PushInstanceLayout<float>(1); // a_Radius
    m_Spheres.PushInstanceLayout<float>(3); // a_Color
    m_Spheres.PushInstanceLayout<float>(1); // a_Emissive

    BuildUnitSphere(m_Spheres);

    UpdateScene(scene);

    return true;
}

void Rasterizer::UpdateScene(const Scene& scene) {
    std::unordered_map<std::uint32_t, gl::VertexArray> previous;
    for (std::size_t i = 0; i < m_Models.size(); ++i) previous.emplace(m_ModelIds[i], std::move(m_Models[i]));

    m_Models.clear();
    m_ModelIds.clear();

    for (const auto& model : scene.Models) {
        m_ModelIds.push_back(model.Id);

        if (const auto found = previous.find(model.Id); found != previous.end()) {
            m_Models.push_back(std::move(found->second));
            continue;
        }

        gl::VertexArray& mesh = m_Models.emplace_back(gl::PrimitiveType::Triangles);
        mesh.SetUsage(gl::BufferUsage::Static);

        mesh.PushLayout<float>(3); // a_Position
        mesh.PushLayout<float>(3); // a_Normal
        mesh.PushLayout<float>(3); // a_Color
        mesh.PushLayout<float>(1); // a_Emissive

        for (const auto& tri : model.Triangles) {
            const gl::Vector3f normal = FaceNormal(tri);

            const bool isLight = tri.Mat.Emission > 0.f;
            const gl::Vector3f surface = isLight ? tri.Mat.Color * tri.Mat.Emission : tri.Mat.Color;

            mesh.Append(
                tri.A, normal, surface, isLight ? 1.f : 0.f,
                tri.B, normal, surface, isLight ? 1.f : 0.f,
                tri.C, normal, surface, isLight ? 1.f : 0.f
            );
        }
    }

    UpdateTransforms(scene);
}

void Rasterizer::UpdateTransforms(const Scene& scene) {
    std::vector<GpuLight> lights;
    m_Transforms.clear();
    m_NormalMatrices.clear();

    for (const auto& model : scene.Models) {
        m_Transforms.push_back(model.Transform);
        m_NormalMatrices.push_back(glm::transpose(glm::inverse(model.Transform)));

        gl::Vector3f center, color, direction;
        float area = 0.f;

        for (const std::uint32_t i : model.Emissive) {
            const Triangle& tri = model.Triangles[i];
            const gl::Vector3f a = TransformPoint(model.Transform, tri.A);
            const gl::Vector3f b = TransformPoint(model.Transform, tri.B);
            const gl::Vector3f c = TransformPoint(model.Transform, tri.C);

            const gl::Vector3f cross = (b - a).Cross(c - a);
            const float triArea = 0.5f * std::sqrt(cross.LengthSquared());

            center += (a + b + c) * (triArea / 3.f);
            color += tri.Mat.Color * tri.Mat.Emission * triArea;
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

    m_Spheres.ClearInstances();

    for (const auto& sphere : scene.Spheres) {
        const bool isLight = sphere.Mat.Emission > 0.f;
        const gl::Vector3f color = isLight ? sphere.Mat.Color * sphere.Mat.Emission : sphere.Mat.Color;

        m_Spheres.AppendInstance(sphere.Origin, sphere.Radius, color, isLight ? 1.f : 0.f);

        if (isLight) lights.push_back({sphere.Origin, sphere.Radius * sphere.Radius, color, 0.f, gl::Vector3f(), 0.f});
    }

    m_LightCount = static_cast<int>(lights.size());

    if (lights.empty()) lights.push_back({});

    m_LightBuffer.Upload(lights);
}

void Rasterizer::Render(const gl::Camera3D camera) {
    if (m_SkyEnabled) {
        m_SkyShader.SetUniform<glm::mat4>("u_InverseCamera", glm::inverse(camera.GetVP()));
        m_SkyShader.SetUniform<gl::Vector3f>("u_CameraPosition", camera.GetPosition());

        glDepthMask(GL_FALSE);
        m_Sky.DrawEmpty(3);
        glDepthMask(GL_TRUE);
    }

    m_LightBuffer.Bind();

    if (!m_Models.empty()) {
        m_Shader.SetUniform("u_Camera", camera);
        m_Shader.SetUniform<int>("u_LightCount", m_LightCount);
        m_Shader.SetUniform<int>("u_Sky", m_SkyEnabled);

        const GLboolean culling = glIsEnabled(GL_CULL_FACE);
        glDisable(GL_CULL_FACE);

        for (std::size_t i = 0; i < m_Models.size(); ++i) {
            if (m_Models[i].GetVertexCount() == 0) continue;

            m_Shader.SetUniform<glm::mat4>("u_Model", m_Transforms[i]);
            m_Shader.SetUniform<glm::mat4>("u_NormalMatrix", m_NormalMatrices[i]);
            m_Models[i].Draw();
        }

        if (culling) glEnable(GL_CULL_FACE);
    }

    if (m_Spheres.GetInstanceCount() > 0) {
        m_SphereShader.SetUniform("u_Camera", camera);
        m_SphereShader.SetUniform<int>("u_LightCount", m_LightCount);
        m_SphereShader.SetUniform<int>("u_Sky", m_SkyEnabled);
        m_Spheres.DrawInstanced();
    }
}

#pragma region Path Tracing

struct GpuMaterial {
    gl::Vector3f Color; float Emission;
    float Roughness; float _pad0[3];
};

struct GpuTriangle {
    gl::Vector3f A; float _pad0;
    gl::Vector3f Edge1; float _pad1;
    gl::Vector3f Edge2; float _pad2;
};

struct GpuSphere {
    gl::Vector3f Origin; float Radius;
};

struct GpuInstance {
    glm::mat4 ToWorld, ToLocal;
    std::uint32_t Root; std::uint32_t _pad0[3];
};

struct GpuEmitter {
    std::uint32_t Instance;
    std::uint32_t Index;
    float Cdf;
};

constexpr std::uint32_t SphereEmitter = 0xFFFFFFFFu;

static_assert(sizeof(GpuMaterial) % 16 == 0);
static_assert(sizeof(GpuTriangle) % 16 == 0);
static_assert(sizeof(GpuSphere) % 16 == 0);
static_assert(sizeof(GpuInstance) % 16 == 0);

bool PathTracer::LoadScene(const Scene& scene) {
    if (!m_Shader.LoadFromFile(
        "Resources/Shaders/path/base.vert",
        "Resources/Shaders/path/base.frag"
    )) return false;

    if (!m_PresentShader.LoadFromFile(
        "Resources/Shaders/path/base.vert",
        "Resources/Shaders/path/present.frag"
    )) return false;

    m_Vertices = gl::VertexArray(gl::PrimitiveType::Triangles);

    UpdateScene(scene);

    return true;
}

void PathTracer::UpdateScene(const Scene& scene) {
    const std::size_t reserved = 2 * (scene.Models.size() + scene.Spheres.size());

    std::vector<BvhNode> nodes(reserved);
    std::vector<GpuTriangle> triangles;
    std::vector<GpuMaterial> materials;

    m_Roots.clear();

    for (const auto& model : scene.Models) {
        const std::uint32_t nodeBase = static_cast<std::uint32_t>(nodes.size());
        const std::uint32_t triangleBase = static_cast<std::uint32_t>(triangles.size());

        m_Roots.push_back(nodeBase);

        for (BvhNode node : model.Nodes) {
            node.First += node.Count == 0 ? nodeBase : triangleBase;
            nodes.push_back(node);
        }

        for (const auto& tri : model.Triangles) {
            triangles.push_back({tri.A, 0.f, tri.B - tri.A, 0.f, tri.C - tri.A, 0.f});
            materials.push_back({tri.Mat.Color, tri.Mat.Emission, tri.Mat.Roughness});
        }
    }

    m_TriangleCount = triangles.size();
    materials.resize(triangles.size() + scene.Spheres.size());

    m_NodeBuffer.Upload(nodes);
    m_TriangleBuffer.Upload(triangles);
    m_MaterialBuffer.Upload(materials);

    UpdateTransforms(scene);
}

template<typename T>
static void Store(gl::SSBO& buffer, const std::vector<T>& data) {
    const std::size_t bytes = data.size() * sizeof(T);

    if (bytes > 0 && bytes == buffer.GetSize()) buffer.Update(data.data(), bytes);
    else buffer.Upload(data);
}

void PathTracer::UpdateTransforms(const Scene& scene) {
    std::vector<BvhItem> items;
    std::vector<std::uint32_t> models;

    for (std::uint32_t i = 0; i < scene.Models.size(); ++i) {
        if (scene.Models[i].Triangles.empty()) continue;

        BvhItem item{{}, {}, false};
        scene.Models[i].Bounds(item.Min, item.Max);
        items.push_back(item);
        models.push_back(i);
    }

    for (const auto& sphere : scene.Spheres) {
        const gl::Vector3f extent{sphere.Radius, sphere.Radius, sphere.Radius};
        items.push_back({sphere.Origin - extent, sphere.Origin + extent, true});
    }

    std::vector<std::uint32_t> order;
    const std::vector<BvhNode> top = BuildBvh(items, order, 2, 1);

    std::vector<GpuInstance> instances;
    std::vector<GpuSphere> spheres;
    std::vector<GpuMaterial> sphereMaterials;
    std::vector<GpuEmitter> emitters;
    float totalPower = 0.f;

    // lights are picked in proportion to the power they give off
    auto addEmitter = [&](const Material& mat, std::uint32_t instance, std::uint32_t index, float area) {
        const float luminance = 0.2126f * mat.Color.x + 0.7152f * mat.Color.y + 0.0722f * mat.Color.z;
        const float power = mat.Emission * luminance * area;
        if (power <= 0.f) return;

        totalPower += power;
        emitters.push_back({instance, index, totalPower});
        };

    std::size_t triangleBase = 0;
    std::vector<std::uint32_t> triangleBases;

    for (const auto& model : scene.Models) {
        triangleBases.push_back(static_cast<std::uint32_t>(triangleBase));
        triangleBase += model.Triangles.size();
    }

    for (const std::uint32_t item : order) {
        if (items[item].IsSphere) {
            constexpr float Pi = 3.14159265f;
            const Sphere& sphere = scene.Spheres[item - models.size()];

            addEmitter(sphere.Mat, SphereEmitter, static_cast<std::uint32_t>(spheres.size()), 4.f * Pi * sphere.Radius * sphere.Radius);

            spheres.push_back({sphere.Origin, sphere.Radius});
            sphereMaterials.push_back({sphere.Mat.Color, sphere.Mat.Emission, sphere.Mat.Roughness});
            continue;
        }

        const std::uint32_t index = models[item];
        const Model& model = scene.Models[index];
        const std::uint32_t instance = static_cast<std::uint32_t>(instances.size());

        for (const std::uint32_t i : model.Emissive) {
            const Triangle& tri = model.Triangles[i];
            const gl::Vector3f cross = TransformVector(model.Transform, tri.B - tri.A).Cross(TransformVector(model.Transform, tri.C - tri.A));

            addEmitter(tri.Mat, instance, triangleBases[index] + i, std::sqrt(cross.LengthSquared()));
        }

        instances.push_back({model.Transform, glm::inverse(model.Transform), m_Roots[index]});
    }

    for (GpuEmitter& emitter : emitters) emitter.Cdf /= totalPower;
    m_TotalPower = totalPower;
    m_EmitterCount = emitters.size();
    m_HasGeometry = !top.empty();

    if (!top.empty()) m_NodeBuffer.Update(top.data(), top.size() * sizeof(BvhNode));
    if (!sphereMaterials.empty()) {
        m_MaterialBuffer.Update(sphereMaterials.data(), sphereMaterials.size() * sizeof(GpuMaterial), m_TriangleCount * sizeof(GpuMaterial));
    }

    Store(m_SphereBuffer, spheres);
    Store(m_InstanceBuffer, instances);
    Store(m_EmitterBuffer, emitters);

    m_StillClock.Restart(); // restart accumulation
}

void PathTracer::resizeBuffers(int width, int height) {
    m_Width = width;
    m_Height = height;
    m_Frame = 0;

    const std::size_t pixels = static_cast<std::size_t>(width) * height;

    m_AccumulationBuffer.Allocate(pixels * 16);
}

void PathTracer::Render(const gl::Camera3D camera) {
    constexpr int MaxSamples = 4096; // the image has converged, stop tracing
    constexpr int StillBounces = 4, MovingBounces = 2;
    constexpr float SettleTime = 0.1f;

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

    m_AccumulationBuffer.Bind();

    if (m_Frame >= MaxSamples) {
        m_PresentShader.SetUniform<int>("u_Width", width);
        m_Vertices.DrawEmpty(3);
        return;
    }

    m_TriangleBuffer.Bind();
    m_SphereBuffer.Bind();
    m_NodeBuffer.Bind();
    m_MaterialBuffer.Bind();
    m_EmitterBuffer.Bind();
    m_InstanceBuffer.Bind();

    m_Shader.SetUniform<gl::Vector3f>("u_Camera.Position", camera.GetPosition());
    m_Shader.SetUniform<gl::Vector3f>("u_Camera.Forward", camera.GetForward());
    m_Shader.SetUniform<gl::Vector3f>("u_Camera.Right", camera.GetRight());
    m_Shader.SetUniform<gl::Vector3f>("u_Camera.Up", camera.GetUp());
    m_Shader.SetUniform<float>("u_Camera.Aspect", camera.GetAspect());
    m_Shader.SetUniform<float>("u_Camera.Scale", std::tan(camera.GetFov().AsRadians() * 0.5f));

    m_Shader.SetUniform<int>("u_Frame", m_Frame);
    m_Shader.SetUniform<int>("u_Bounces", moving ? MovingBounces : StillBounces);
    m_Shader.SetUniform<int>("u_Width", width);
    m_Shader.SetUniform<int>("u_Sky", m_SkyEnabled);

    m_Shader.SetUniform<int>("u_HasGeometry", m_HasGeometry);
    m_Shader.SetUniform<int>("u_TriangleCount", static_cast<int>(m_TriangleCount));
    m_Shader.SetUniform<int>("u_EmitterCount", static_cast<int>(m_EmitterCount));
    m_Shader.SetUniform<float>("u_TotalPower", std::max(m_TotalPower, 1e-8f));

    m_Vertices.DrawEmpty(3);

    gl::Barrier(gl::BarrierType::Storage);

    if (!moving) ++m_Frame;
}
