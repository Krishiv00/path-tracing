#pragma once

#include "Scene.hpp"

#include "GLIM/Graphics.hpp"

class Renderer {
protected:
    gl::Shader m_Shader;
    gl::VertexArray m_Vertices;

public:
    virtual bool LoadScene(const Scene& scene) = 0;
    virtual void Render(const gl::Camera3D camera) = 0;
};

class Rasterizer : public Renderer {
private:
    gl::Shader m_SphereShader;
    gl::VertexArray m_Spheres;

    gl::Shader m_SkyShader;
    gl::VertexArray m_Sky;

public:
    virtual bool LoadScene(const Scene& scene) override;
    virtual void Render(const gl::Camera3D camera) override;
};

class PathTracer : public Renderer {
private:
    gl::SSBO m_TriangleBuffer{0};
    gl::SSBO m_SphereBuffer{1};
    gl::SSBO m_NodeBuffer{2};
    gl::SSBO m_MaterialBuffer{3};

public:
    virtual bool LoadScene(const Scene& scene) override;
    virtual void Render(const gl::Camera3D camera) override;
};
