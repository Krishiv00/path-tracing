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

    m_Shader.SetUniform("u_Camera", camera);
    m_Vertices.Draw();

    m_SphereShader.SetUniform("u_Camera", camera);
    m_Spheres.DrawInstanced();
}
