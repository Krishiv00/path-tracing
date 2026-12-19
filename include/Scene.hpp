#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include <cstdint>

#include <glm/glm.hpp>

#include "GLIM/System/Vector2.hpp"
#include "GLIM/System/Vector3.hpp"

constexpr std::uint32_t NoTexture = 0xFFFFFFFFu;

struct Material {
    gl::Vector3f Color;
    float Emission = 0.f;
    float Roughness = 1.f;
    float Metallic = 0.f;
    float Transmission = 0.f;
    float Ior = 1.5f;

    std::uint32_t DiffuseMap = NoTexture;
    std::uint32_t RoughnessMap = NoTexture;
    std::uint32_t MetallicMap = NoTexture;
    std::uint32_t NormalMap = NoTexture;
};

struct Triangle {
    gl::Vector3f A, B, C;
    Material Mat;
    gl::Vector3f NA, NB, NC;
    gl::Vector2f TA, TB, TC;
};

struct Sphere {
    gl::Vector3f Origin;
    float Radius;
    Material Mat;
};

struct BvhNode {
    gl::Vector3f Min;
    std::uint32_t First;
    gl::Vector3f Max;
    std::uint32_t Count;
};

static_assert(sizeof(BvhNode) % 16 == 0);

inline gl::Vector3f TransformPoint(const glm::mat4& m, gl::Vector3f p) {
    const glm::vec4 v = m * glm::vec4(p.x, p.y, p.z, 1.f);
    return {v.x, v.y, v.z};
}

inline gl::Vector3f TransformVector(const glm::mat4& m, gl::Vector3f p) {
    const glm::vec4 v = m * glm::vec4(p.x, p.y, p.z, 0.f);
    return {v.x, v.y, v.z};
}

inline std::uint32_t NextModelId() {
    static std::uint32_t next = 0;
    return next++;
}

class Model {
private:
    mutable glm::mat4 m_BoundsKey{0.f}, m_RadiusKey{0.f};
    mutable gl::Vector3f m_Min, m_Max, m_RadiusCenter;
    mutable float m_Radius = 0.f;

public:
    std::string Name;
    std::uint32_t Id = NextModelId();

    std::vector<Triangle> Triangles;

    glm::mat4 Transform{1.f};

    std::vector<BvhNode> Nodes;
    std::vector<std::uint32_t> EmissiveTriangles;

    void Build();

    void Bounds(gl::Vector3f& min, gl::Vector3f& max) const;

    float BoundingRadius(gl::Vector3f center) const;

    bool Raycast(gl::Vector3f origin, gl::Vector3f direction, float& t) const;
};

struct TextureSource {
    std::filesystem::path Path;
    bool Normal = false;
};

struct TextureLibrary {
    std::vector<TextureSource> Sources;
    std::uint32_t Add(const std::filesystem::path& path, bool normal);
};

struct Scene {
    std::vector<Model> Models;
    std::vector<Sphere> Spheres;
    TextureLibrary Textures;
};

extern bool LoadModel(const std::filesystem::path& filepath, Model& model, TextureLibrary& textures);
extern void FitModel(Model& model, gl::Vector3f anchor, float size);
