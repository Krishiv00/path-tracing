#pragma once

#include "Scene.hpp"

#include "GLIM/Graphics.hpp"
#include "GLIM/System/Clock.hpp"

class Renderer {
protected:
    gl::Shader m_Shader;
    gl::VertexArray m_Vertices;

public:
    virtual bool LoadScene(const Scene& scene) = 0;
    virtual void UpdateScene(const Scene& scene) = 0;
    virtual void Render(const gl::Camera3D camera) = 0;
};

class Rasterizer : public Renderer {
private:
    gl::Shader m_SphereShader;
    gl::VertexArray m_Spheres;

    gl::Shader m_SkyShader;
    gl::VertexArray m_Sky;

    gl::SSBO m_LightBuffer{8};
    int m_LightCount = 0;

public:
    virtual bool LoadScene(const Scene& scene) override;
    virtual void UpdateScene(const Scene& scene) override;
    virtual void Render(const gl::Camera3D camera) override;
};

class PathTracer : public Renderer {
private:
    void resizeBuffers(int width, int height);

    gl::SSBO m_TriangleBuffer{0};
    gl::SSBO m_SphereBuffer{1};
    gl::SSBO m_NodeBuffer{2};
    gl::SSBO m_MaterialBuffer{3};
    gl::SSBO m_EmitterBuffer{9};

    gl::ComputeShader m_DenoiseShader;
    gl::Shader m_PresentShader;

    gl::SSBO m_SurfaceBuffer{4};
    gl::SSBO m_LightingBuffers[2]{5, 6};
    gl::SSBO m_AccumulationBuffer{7};

    gl::Vector3f m_LastPosition, m_LastForward;
    float m_LastFov = 0.f;
    gl::Clock m_StillClock;
    int m_Frame = 0;

    int m_Width = 0, m_Height = 0;
    bool m_Denoise = true;

public:
    void ToggleDenoiser() {
        m_Denoise = !m_Denoise;
    }

    virtual bool LoadScene(const Scene& scene) override;
    virtual void UpdateScene(const Scene& scene) override;
    virtual void Render(const gl::Camera3D camera) override;
};
