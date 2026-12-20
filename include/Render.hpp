#pragma once

#include <cstdint>
#include <vector>

#include "Scene.hpp"

#include "GLIM/Graphics.hpp"
#include "GLIM/System/Clock.hpp"

class Renderer {
protected:
    bool m_SkyEnabled = true;

public:
    virtual ~Renderer() = default;

    virtual void SetSky(bool enabled) {
        m_SkyEnabled = enabled;
    }

    virtual bool LoadScene(const Scene& scene) = 0;
    virtual void UpdateScene(const Scene& scene) = 0;
    virtual void UpdateTransforms(const Scene& scene) = 0;
    virtual void Render(const gl::Camera3D camera) = 0;
};

class Rasterizer : public Renderer {
private:
    gl::Shader m_Shader;
    gl::Shader m_SphereShader;
    gl::VertexArray m_Spheres;

    std::vector<gl::VertexArray> m_Models;
    std::vector<std::uint32_t> m_ModelIds;
    std::vector<glm::mat4> m_Transforms;
    std::vector<glm::mat4> m_NormalMatrices;

    gl::Shader m_SkyShader;
    gl::VertexArray m_Sky;

    gl::SSBO m_LightBuffer{0};
    int m_LightCount = 0;

    gl::TextureArray m_TextureArray;
    std::vector<std::uint32_t> m_Layers;

public:
    Rasterizer() = default;
    Rasterizer(const Rasterizer&) = delete;
    Rasterizer& operator=(const Rasterizer&) = delete;
    ~Rasterizer() override;

    virtual bool LoadScene(const Scene& scene) override;
    virtual void UpdateScene(const Scene& scene) override;
    virtual void UpdateTransforms(const Scene& scene) override;
    virtual void Render(const gl::Camera3D camera) override;
};

class PathTracer : public Renderer {
private:
    void resizeBuffers(int width, int height);
    void uploadTextures(const TextureLibrary& library);
    void present(int width);

    gl::SSBO m_TriangleBuffer{0};
    gl::SSBO m_SphereBuffer{1};
    gl::SSBO m_NodeBuffer{2};
    gl::SSBO m_MaterialBuffer{3};
    gl::SSBO m_EmitterBuffer{5};
    gl::SSBO m_InstanceBuffer{6};
    gl::SSBO m_ShadingBuffer{7};

    gl::TextureArray m_TextureArray;
    std::vector<std::uint32_t> m_Layers;

    struct EmitterRecord {
        std::uint32_t Triangle;
        std::uint32_t Material;
    };

    struct EmitterShape {
        gl::Vector3f Center, Normal;
        float Area, Power;
    };

    struct ModelEmitters {
        std::uint32_t Id = 0;
        std::vector<EmitterRecord> Records;
        std::vector<EmitterShape> Shapes;
        glm::mat3 Linear{0.f};
        bool Valid = false;
    };

    std::vector<std::uint32_t> m_ModelRoots;
    std::vector<ModelEmitters> m_ModelEmitters;
    std::uint32_t m_TopRoot = 0;
    std::size_t m_PaletteCount = 0;
    std::size_t m_EmitterCount = 0;
    bool m_HasGeometry = false;
    float m_TotalPower = 0.f;

    gl::ComputeShader m_TraceShader;
    gl::Shader m_PresentShader;
    gl::VertexArray m_Vertices;

    gl::SSBO m_AccumulationBuffer{4};

    gl::Vector3f m_LastPosition, m_LastForward;
    gl::Angle m_LastFov;
    gl::Clock m_ChangeClock;
    int m_Samples = 0;

    int m_Width = 0, m_Height = 0;

public:
    PathTracer() = default;
    PathTracer(const PathTracer&) = delete;
    PathTracer& operator=(const PathTracer&) = delete;
    ~PathTracer() override;

    virtual void SetSky(bool enabled) override {
        m_SkyEnabled = enabled;
        m_ChangeClock.Restart();
    }

    virtual bool LoadScene(const Scene& scene) override;
    virtual void UpdateScene(const Scene& scene) override;
    virtual void UpdateTransforms(const Scene& scene) override;
    virtual void Render(const gl::Camera3D camera) override;
};
