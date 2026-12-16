#include <cmath>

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

    // triangles
    m_Vertices = gl::VertexArray(gl::PrimitiveType::Triangles);
    m_Vertices.SetUsage(gl::BufferUsage::Static);

    m_Vertices.PushLayout<float>(3); // a_Position
    m_Vertices.PushLayout<float>(3); // a_Normal
    m_Vertices.PushLayout<float>(3); // a_Color

    for (const auto& model : scene.Models) {
        for (const auto& tri : model.Triangles) {
            const gl::Vector3f edge1 = tri.B - tri.A;
            const gl::Vector3f edge2 = tri.C - tri.A;
            const gl::Vector3f normal = edge1.Cross(edge2).Normalize();

            m_Vertices.Append(
                tri.A, normal, tri.Mat.Color,
                tri.B, normal, tri.Mat.Color,
                tri.C, normal, tri.Mat.Color
            );
        }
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
        m_Spheres.AppendInstance(sphere.Origin, sphere.Radius, sphere.Mat.Color);
    }

    return true;
}

void Rasterizer::Render(const gl::Camera3D camera) {
    m_SkyShader.SetUniform<glm::mat4>("u_InverseCamera", glm::inverse(camera.GetVP()));
    m_SkyShader.SetUniform<gl::Vector3f>("u_CameraPosition", camera.GetPosition());

    glDepthMask(GL_FALSE);
    m_Sky.DrawEmpty(3);
    glDepthMask(GL_TRUE);

    if (m_Vertices.GetVertexCount() > 0) {
        m_Shader.SetUniform("u_Camera", camera);
        m_Vertices.Draw();
    }

    if (m_Spheres.GetInstanceCount() > 0) {
        m_SphereShader.SetUniform("u_Camera", camera);
        m_Spheres.DrawInstanced();
    }
}

#pragma region Path Tracing

bool PathTracer::LoadScene(const Scene& scene) {
    struct GpuMaterial {
        gl::Vector3f Color; float _pad0;
    };

    struct GpuTriangle {
        gl::Vector3f A; float _pad0;
        gl::Vector3f B; float _pad1;
        gl::Vector3f C; float _pad2;
        GpuMaterial Mat;
    };

    struct GpuSphere {
        gl::Vector3f Origin; float Radius;
        GpuMaterial Mat;
    };

    static_assert(sizeof(GpuTriangle) == 64);
    static_assert(sizeof(GpuSphere) == 32);

    if (!m_Shader.LoadFromFile(
        "Resources/Shaders/path/base.vert",
        "Resources/Shaders/path/base.frag"
    )) return false;

    m_Vertices = gl::VertexArray(gl::PrimitiveType::Triangles);

    std::vector<GpuTriangle> triangles;

    for (const auto& model : scene.Models) {
        for (const auto& tri : model.Triangles) {
            triangles.push_back({tri.A, 0.f, tri.B, 0.f, tri.C, 0.f, {tri.Mat.Color, 0.f}});
        }
    }

    std::vector<GpuSphere> spheres;
    spheres.reserve(scene.Spheres.size());

    for (const auto& sphere : scene.Spheres) {
        spheres.push_back({sphere.Origin, sphere.Radius, {sphere.Mat.Color, 0.f}});
    }

    m_TriangleBuffer.Upload(triangles);
    m_SphereBuffer.Upload(spheres);

    return true;
}

void PathTracer::Render(const gl::Camera3D camera) {
    m_Shader.SetUniform<gl::Vector3f>("u_Camera.Position", camera.GetPosition());
    m_Shader.SetUniform<gl::Vector3f>("u_Camera.Forward", camera.GetForward());
    m_Shader.SetUniform<gl::Vector3f>("u_Camera.Right", camera.GetRight());
    m_Shader.SetUniform<gl::Vector3f>("u_Camera.Up", camera.GetUp());
    m_Shader.SetUniform<float>("u_Camera.Aspect", camera.GetAspect());
    m_Shader.SetUniform<float>("u_Camera.Fov", camera.GetFov());

    m_TriangleBuffer.Bind();
    m_SphereBuffer.Bind();

    m_Vertices.DrawEmpty(3);
}
