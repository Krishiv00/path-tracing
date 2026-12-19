#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <unordered_map>

#include "Bvh.hpp"
#include "Render.hpp"

constexpr int TextureSize = 1024;
constexpr GLuint TextureUnit = 7;

static void BuildTextureArray(const TextureLibrary& library, GLuint& array, std::vector<std::uint32_t>& layers);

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
    m_Spheres.PushInstanceLayout<float>(4); // a_Params

    BuildUnitSphere(m_Spheres);

    UpdateScene(scene);

    return true;
}

Rasterizer::~Rasterizer() {
    if (m_TextureArray) glDeleteTextures(1, &m_TextureArray);
}

void Rasterizer::UpdateScene(const Scene& scene) {
    BuildTextureArray(scene.Textures, m_TextureArray, m_Layers);

    auto layer = [&](std::uint32_t map) {
        return map < m_Layers.size() && m_Layers[map] != NoTexture ? static_cast<float>(m_Layers[map]) : -1.f;
    };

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
        mesh.PushLayout<float>(2); // a_UV
        mesh.PushLayout<float>(4); // a_Params: roughness, metallic, transmission, ior
        mesh.PushLayout<float>(4); // a_Layers: diffuse, roughness, metallic, normal

        for (const auto& tri : model.Triangles) {
            const gl::Vector3f face = FaceNormal(tri);
            auto smooth = [&](gl::Vector3f n) { return n.LengthSquared() > 1e-8f ? n : face; };

            const Material& mat = tri.Mat;
            const bool isLight = mat.Emission > 0.f;
            const gl::Vector3f surface = isLight ? mat.Color * mat.Emission : mat.Color;
            const float emissive = isLight ? 1.f : 0.f;

            auto vertex = [&](gl::Vector3f position, gl::Vector3f normal, gl::Vector2f uv) {
                mesh.Append(
                    position, smooth(normal), surface, emissive, uv,
                    mat.Roughness, mat.Metallic, mat.Transmission, mat.Ior,
                    layer(mat.DiffuseMap), layer(mat.RoughnessMap), layer(mat.MetallicMap), layer(mat.NormalMap)
                );
            };

            vertex(tri.A, tri.NA, tri.TA);
            vertex(tri.B, tri.NB, tri.TB);
            vertex(tri.C, tri.NC, tri.TC);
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

        for (const std::uint32_t i : model.EmissiveTriangles) {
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
        const float facing = std::sqrt(direction.LengthSquared());
        const bool flat = facing > 0.9f * area;

        lights.push_back({
            center * (1.f / area), area / (flat ? Pi : 4.f * Pi),
            color * (1.f / area), 0.f,
            flat ? direction * (1.f / facing) : gl::Vector3f(), 0.f
        });
    }

    m_Spheres.ClearInstances();

    for (const auto& sphere : scene.Spheres) {
        const bool isLight = sphere.Mat.Emission > 0.f;
        const gl::Vector3f color = isLight ? sphere.Mat.Color * sphere.Mat.Emission : sphere.Mat.Color;

        m_Spheres.AppendInstance(
            sphere.Origin, sphere.Radius, color, isLight ? 1.f : 0.f,
            sphere.Mat.Roughness, sphere.Mat.Metallic, sphere.Mat.Transmission, sphere.Mat.Ior
        );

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
    glBindTextureUnit(TextureUnit, m_TextureArray);

    // opaque surfaces first, then see-through ones blended on top
    for (int pass = 0; pass < 2; ++pass) {
        if (pass == 1) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
        }

        auto setup = [&](gl::Shader& shader) {
            shader.SetUniform("u_Camera", camera);
            shader.SetUniform<gl::Vector3f>("u_CameraPosition", camera.GetPosition());
            shader.SetUniform<int>("u_LightCount", m_LightCount);
            shader.SetUniform<int>("u_Sky", m_SkyEnabled);
            shader.SetUniform<int>("u_Pass", pass);
            shader.SetUniform<int>("u_Textures", static_cast<int>(TextureUnit));
        };

        if (!m_Models.empty()) {
            setup(m_Shader);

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
            setup(m_SphereShader);
            m_Spheres.DrawInstanced();
        }

        if (pass == 1) {
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
        }
    }
}

#pragma region Path Tracing

struct GpuMaterial {
    gl::Vector3f Color; float Emission;
    float Roughness, Metallic, Transmission, Ior;
    std::uint32_t DiffuseMap, RoughnessMap, MetallicMap, NormalMap;
};

struct GpuShading {
    gl::Vector3f NormalA; float UA;
    gl::Vector3f NormalB; float UB;
    gl::Vector3f NormalC; float UC;
    float VA, VB, VC, _pad0;
};

struct GpuTriangle {
    gl::Vector3f A; std::uint32_t Material;
    gl::Vector3f Edge1; float _pad0;
    gl::Vector3f Edge2; float _pad1;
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
    std::uint32_t Material;
    gl::Vector3f Center;
    float Area;
    gl::Vector3f Normal;
    float Power;
};

constexpr std::uint32_t SphereEmitter = 0xFFFFFFFFu;

static_assert(sizeof(GpuMaterial) % 16 == 0);
static_assert(sizeof(GpuShading) % 16 == 0);
static_assert(sizeof(GpuTriangle) % 16 == 0);
static_assert(sizeof(GpuSphere) % 16 == 0);
static_assert(sizeof(GpuInstance) % 16 == 0);
static_assert(sizeof(GpuEmitter) % 16 == 0);

bool PathTracer::LoadScene(const Scene& scene) {
    if (!m_TraceShader.LoadFromFile("Resources/Shaders/path/trace.comp")) return false;

    if (!m_PresentShader.LoadFromFile(
        "Resources/Shaders/path/present.vert",
        "Resources/Shaders/path/present.frag"
    )) return false;

    m_Vertices = gl::VertexArray(gl::PrimitiveType::Triangles);

    UpdateScene(scene);

    return true;
}

static GpuMaterial ToGpu(const Material& m, const std::vector<std::uint32_t>& layers) {
    auto layer = [&](std::uint32_t map) { return map < layers.size() ? layers[map] : NoTexture; };

    return {
        m.Color, m.Emission,
        m.Roughness, m.Metallic, m.Transmission, m.Ior,
        layer(m.DiffuseMap), layer(m.RoughnessMap), layer(m.MetallicMap), layer(m.NormalMap)
    };
}

class MaterialPalette {
private:
    static constexpr std::size_t Words = sizeof(GpuMaterial) / sizeof(std::uint32_t);

    struct Key {
        std::uint32_t Bits[Words];

        explicit Key(const GpuMaterial& m) {
            std::memcpy(Bits, &m, sizeof(Bits));
        }

        bool operator==(const Key& other) const {
            return std::memcmp(Bits, other.Bits, sizeof(Bits)) == 0;
        }
    };

    struct KeyHash {
        std::size_t operator()(const Key& key) const {
            std::size_t hash = 1469598103934665603ull;

            for (const std::uint32_t bits : key.Bits) {
                hash ^= bits;
                hash *= 1099511628211ull;
            }

            return hash;
        }
    };

    const std::vector<std::uint32_t>& m_Layers;
    std::vector<GpuMaterial> m_Entries;
    std::unordered_map<Key, std::uint32_t, KeyHash> m_Lookup;
    Key m_LastKey{GpuMaterial{}};
    std::uint32_t m_Last = 0xFFFFFFFFu;

public:
    explicit MaterialPalette(const std::vector<std::uint32_t>& layers) : m_Layers(layers) {}

    std::uint32_t Index(const Material& material) {
        const GpuMaterial gpu = ToGpu(material, m_Layers);
        const Key key(gpu);
        if (m_Last != 0xFFFFFFFFu && key == m_LastKey) return m_Last;

        const auto [it, added] = m_Lookup.try_emplace(key, static_cast<std::uint32_t>(m_Entries.size()));
        if (added) m_Entries.push_back(gpu);

        m_LastKey = key;
        return m_Last = it->second;
    }

    std::vector<GpuMaterial> Take() {
        return std::move(m_Entries);
    }
};

static bool ReadLayer(const TextureSource& source, std::vector<std::uint8_t>& layer) {
    gl::Texture texture;
    if (!texture.LoadFromFile(source.Path)) return false;

    const GLuint id = texture.GetId();

    GLint width = 0, height = 0, format = 0;
    glGetTextureLevelParameteriv(id, 0, GL_TEXTURE_WIDTH, &width);
    glGetTextureLevelParameteriv(id, 0, GL_TEXTURE_HEIGHT, &height);
    glGetTextureLevelParameteriv(id, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
    if (width <= 0 || height <= 0) return false;

    GLint level = 0;
    while ((std::max(width, height) >> (level + 1)) >= TextureSize) ++level;

    GLint levelWidth = 0, levelHeight = 0;
    glGetTextureLevelParameteriv(id, level, GL_TEXTURE_WIDTH, &levelWidth);
    glGetTextureLevelParameteriv(id, level, GL_TEXTURE_HEIGHT, &levelHeight);

    if (levelWidth <= 0 || levelHeight <= 0) {
        level = 0;
        levelWidth = width;
        levelHeight = height;
    }

    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(levelWidth) * levelHeight * 4);
    glGetTextureImage(id, level, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(pixels.size()), pixels.data());

    if (format == GL_R8 || format == GL_RG8) {
        for (std::size_t i = 0; i < pixels.size(); i += 4) pixels[i + 1] = pixels[i + 2] = pixels[i];
    }

    if (source.Normal) {
        double red = 0.0, blue = 0.0;

        for (std::size_t i = 0; i < pixels.size(); i += 4) {
            red += pixels[i];
            blue += pixels[i + 2];
        }

        if ((blue - red) / (static_cast<double>(pixels.size() / 4) * 255.0) < 0.15) return false;
    }

    auto texel = [&](int x, int y, int c) {
        x = std::clamp(x, 0, levelWidth - 1);
        y = std::clamp(y, 0, levelHeight - 1);
        return static_cast<float>(pixels[(static_cast<std::size_t>(y) * levelWidth + x) * 4 + c]);
    };

    layer.resize(static_cast<std::size_t>(TextureSize) * TextureSize * 4);

    for (int y = 0; y < TextureSize; ++y) {
        const float fy = (y + 0.5f) * levelHeight / TextureSize - 0.5f;
        const int y0 = static_cast<int>(std::floor(fy));
        const float ty = fy - y0;

        for (int x = 0; x < TextureSize; ++x) {
            const float fx = (x + 0.5f) * levelWidth / TextureSize - 0.5f;
            const int x0 = static_cast<int>(std::floor(fx));
            const float tx = fx - x0;

            for (int c = 0; c < 4; ++c) {
                const float top = texel(x0, y0, c) * (1.f - tx) + texel(x0 + 1, y0, c) * tx;
                const float bottom = texel(x0, y0 + 1, c) * (1.f - tx) + texel(x0 + 1, y0 + 1, c) * tx;

                layer[(static_cast<std::size_t>(y) * TextureSize + x) * 4 + c] = static_cast<std::uint8_t>(top * (1.f - ty) + bottom * ty + 0.5f);
            }
        }
    }

    return true;
}

static void BuildTextureArray(const TextureLibrary& library, GLuint& array, std::vector<std::uint32_t>& layerOf) {
    if (array != 0 && library.Sources.size() == layerOf.size()) return;

    std::vector<std::vector<std::uint8_t>> layers;
    layerOf.assign(library.Sources.size(), NoTexture);

    for (std::size_t i = 0; i < library.Sources.size(); ++i) {
        std::vector<std::uint8_t> layer;
        if (!ReadLayer(library.Sources[i], layer)) {
            std::fprintf(stderr, "[TEXTURE WARNING] could not use %s\n", library.Sources[i].Path.string().c_str());
            continue;
        }

        layerOf[i] = static_cast<std::uint32_t>(layers.size());
        layers.push_back(std::move(layer));
    }

    if (array != 0) glDeleteTextures(1, &array);

    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &array);
    glTextureStorage3D(array, 1, GL_RGBA8, TextureSize, TextureSize, static_cast<GLsizei>(std::max<std::size_t>(layers.size(), 1)));

    for (std::size_t i = 0; i < layers.size(); ++i) {
        glTextureSubImage3D(array, 0, 0, 0, static_cast<GLint>(i), TextureSize, TextureSize, 1, GL_RGBA, GL_UNSIGNED_BYTE, layers[i].data());
    }

    glTextureParameteri(array, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(array, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(array, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(array, GL_TEXTURE_WRAP_T, GL_REPEAT);
}

void PathTracer::uploadTextures(const TextureLibrary& library) {
    BuildTextureArray(library, m_TextureArray, m_Layers);
}

PathTracer::~PathTracer() {
    if (m_TextureArray != 0) glDeleteTextures(1, &m_TextureArray);
}

void PathTracer::UpdateScene(const Scene& scene) {
    std::size_t triangleTotal = 0;
    for (const auto& model : scene.Models) triangleTotal += model.Triangles.size();

    if (triangleTotal >= RefIndexLimit) {
        std::fprintf(stderr, "[PathTracer] %zu triangles do not fit the 26 bit leaf index, scene not uploaded\n", triangleTotal);
        return;
    }

    const std::size_t reserved = scene.Models.size() + scene.Spheres.size();

    std::vector<WideNode> nodes(reserved);
    std::vector<GpuTriangle> triangles;
    triangles.reserve(triangleTotal);
    std::vector<GpuShading> shading;
    shading.reserve(triangleTotal);

    uploadTextures(scene.Textures);
    MaterialPalette palette(m_Layers);

    m_ModelRoots.clear();
    m_ModelEmitters.clear();

    for (const auto& model : scene.Models) {
        const std::uint32_t triangleBase = static_cast<std::uint32_t>(triangles.size());

        m_ModelRoots.push_back(PackWideBvh(model.Nodes, triangleBase, nodes));

        for (const auto& tri : model.Triangles) {
            triangles.push_back({tri.A, palette.Index(tri.Mat), tri.B - tri.A, 0.f, tri.C - tri.A, 0.f});
            shading.push_back({tri.NA, tri.TA.x, tri.NB, tri.TB.x, tri.NC, tri.TC.x, tri.TA.y, tri.TB.y, tri.TC.y, 0.f});
        }

        ModelEmitters& emitters = m_ModelEmitters.emplace_back();
        emitters.Id = model.Id;
        emitters.Records.reserve(model.EmissiveTriangles.size());

        for (const std::uint32_t i : model.EmissiveTriangles) {
            emitters.Records.push_back({triangleBase + i, palette.Index(model.Triangles[i].Mat)});
        }
    }

    std::vector<GpuMaterial> materials = palette.Take();
    m_PaletteCount = materials.size();
    materials.resize(m_PaletteCount + scene.Spheres.size());

    m_NodeBuffer.Upload(nodes);
    m_TriangleBuffer.Upload(triangles);
    m_MaterialBuffer.Upload(materials);
    m_ShadingBuffer.Upload(shading);

    UpdateTransforms(scene);
}

template<typename T>
static void UploadOrUpdate(gl::SSBO& buffer, const std::vector<T>& data) {
    const std::size_t bytes = data.size() * sizeof(T);

    if (bytes > 0 && bytes == buffer.GetSize()) buffer.Update(data.data(), bytes);
    else buffer.Upload(data);
}

static float EmitterPower(const Material& mat, float area) {
    const float luminance = 0.2126f * mat.Color.x + 0.7152f * mat.Color.y + 0.0722f * mat.Color.z;
    return mat.Emission * luminance * area;
}

void PathTracer::UpdateTransforms(const Scene& scene) {
    bool stale = m_ModelEmitters.size() != scene.Models.size();
    for (std::size_t i = 0; !stale && i < scene.Models.size(); ++i) stale = m_ModelEmitters[i].Id != scene.Models[i].Id;

    if (stale) {
        UpdateScene(scene);
        return;
    }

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

    std::vector<WideNode> topNodes;
    const std::uint32_t topRoot = PackWideBvh(top, 0, topNodes);

    std::vector<GpuInstance> instances;
    std::vector<GpuSphere> spheres;
    std::vector<GpuMaterial> sphereMaterials;
    std::vector<GpuEmitter> emitters;
    float totalPower = 0.f;

    auto addEmitter = [&](std::uint32_t instance, std::uint32_t index, std::uint32_t material, const EmitterShape& shape) {
        if (shape.Power <= 0.f) return;

        totalPower += shape.Power;
        emitters.push_back({instance, index, totalPower, material, shape.Center, shape.Area, shape.Normal, shape.Power});
        };

    for (const std::uint32_t item : order) {
        if (items[item].IsSphere) {
            constexpr float Pi = 3.14159265f;
            const Sphere& sphere = scene.Spheres[item - models.size()];
            const std::uint32_t index = static_cast<std::uint32_t>(spheres.size());

            const float area = 4.f * Pi * sphere.Radius * sphere.Radius;

            addEmitter(SphereEmitter, index, static_cast<std::uint32_t>(m_PaletteCount) + index, {sphere.Origin, gl::Vector3f(0.f, 0.f, 0.f), area, EmitterPower(sphere.Mat, area)});

            spheres.push_back({sphere.Origin, sphere.Radius});
            sphereMaterials.push_back(ToGpu(sphere.Mat, m_Layers));
            continue;
        }

        const std::uint32_t index = models[item];
        const Model& model = scene.Models[index];
        const std::uint32_t instance = static_cast<std::uint32_t>(instances.size());

        ModelEmitters& cache = m_ModelEmitters[index];
        const glm::mat3 linear(model.Transform);

        if (!cache.Valid || cache.Linear != linear) {
            cache.Shapes.resize(cache.Records.size());

            for (std::size_t r = 0; r < cache.Records.size(); ++r) {
                const Triangle& tri = model.Triangles[model.EmissiveTriangles[r]];
                const gl::Vector3f cross = TransformVector(model.Transform, tri.B - tri.A).Cross(TransformVector(model.Transform, tri.C - tri.A));

                const float length = std::sqrt(cross.LengthSquared());
                const float area = 0.5f * length; // same units as spheres

                cache.Shapes[r] = {
                    (tri.A + tri.B + tri.C) * (1.f / 3.f),
                    length > 0.f ? cross * (1.f / length) : gl::Vector3f(0.f, 1.f, 0.f),
                    area, EmitterPower(tri.Mat, area)
                };
            }

            cache.Linear = linear;
            cache.Valid = true;
        }

        for (std::size_t r = 0; r < cache.Records.size(); ++r) {
            EmitterShape shape = cache.Shapes[r];
            shape.Center = TransformPoint(model.Transform, shape.Center);

            addEmitter(instance, cache.Records[r].Triangle, cache.Records[r].Material, shape);
        }

        instances.push_back({model.Transform, glm::inverse(model.Transform), m_ModelRoots[index]});
    }

    for (GpuEmitter& emitter : emitters) emitter.Cdf /= totalPower;
    m_TotalPower = totalPower;
    m_EmitterCount = emitters.size();
    m_HasGeometry = !top.empty();
    m_TopRoot = topRoot;

    if (!topNodes.empty()) m_NodeBuffer.Update(topNodes.data(), topNodes.size() * sizeof(WideNode));
    if (!sphereMaterials.empty()) {
        m_MaterialBuffer.Update(sphereMaterials.data(), sphereMaterials.size() * sizeof(GpuMaterial), m_PaletteCount * sizeof(GpuMaterial));
    }

    UploadOrUpdate(m_SphereBuffer, spheres);
    UploadOrUpdate(m_InstanceBuffer, instances);
    UploadOrUpdate(m_EmitterBuffer, emitters);

    m_ChangeClock.Restart(); // restart accumulation
}

void PathTracer::resizeBuffers(int width, int height) {
    m_Width = width;
    m_Height = height;
    m_Samples = 0;

    const std::size_t pixels = static_cast<std::size_t>(width) * height;

    m_AccumulationBuffer.Allocate(pixels * 16);
}

void PathTracer::present(int width) {
    m_PresentShader.SetUniform<int>("u_Width", width);
    m_Vertices.DrawEmpty(3);
}

void PathTracer::Render(const gl::Camera3D camera) {
    constexpr int MaxSamples = 4096; // the image has converged, stop tracing
    constexpr int StillBounces = 6, MovingBounces = 3;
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
        m_ChangeClock.Restart();
    }

    const bool moving = m_ChangeClock.GetElapsedTime() < SettleTime;
    if (moving) m_Samples = 0;

    m_AccumulationBuffer.Bind();

    if (m_Samples >= MaxSamples) {
        present(width);
        return;
    }

    m_TriangleBuffer.Bind();
    m_SphereBuffer.Bind();
    m_NodeBuffer.Bind();
    m_MaterialBuffer.Bind();
    m_EmitterBuffer.Bind();
    m_InstanceBuffer.Bind();
    m_ShadingBuffer.Bind();

    glBindTextureUnit(TextureUnit, m_TextureArray);
    m_TraceShader.SetUniform<int>("u_Textures", static_cast<int>(TextureUnit));

    m_TraceShader.SetUniform<gl::Vector3f>("u_Camera.Position", camera.GetPosition());
    m_TraceShader.SetUniform<gl::Vector3f>("u_Camera.Forward", camera.GetForward());
    m_TraceShader.SetUniform<gl::Vector3f>("u_Camera.Right", camera.GetRight());
    m_TraceShader.SetUniform<gl::Vector3f>("u_Camera.Up", camera.GetUp());
    m_TraceShader.SetUniform<float>("u_Camera.Aspect", camera.GetAspect());
    m_TraceShader.SetUniform<float>("u_Camera.Scale", std::tan(camera.GetFov().AsRadians() * 0.5f));

    m_TraceShader.SetUniform<int>("u_Samples", m_Samples);
    m_TraceShader.SetUniform<int>("u_Bounces", moving ? MovingBounces : StillBounces);
    m_TraceShader.SetUniform<int>("u_Width", width);
    m_TraceShader.SetUniform<int>("u_Height", height);
    m_TraceShader.SetUniform<int>("u_Sky", m_SkyEnabled);

    m_TraceShader.SetUniform<int>("u_HasGeometry", m_HasGeometry);
    m_TraceShader.SetUniform<int>("u_SphereMaterialBase", static_cast<int>(m_PaletteCount));
    m_TraceShader.SetUniform<int>("u_TopRoot", static_cast<int>(m_TopRoot));
    m_TraceShader.SetUniform<int>("u_EmitterCount", static_cast<int>(m_EmitterCount));
    m_TraceShader.SetUniform<float>("u_TotalPower", std::max(m_TotalPower, 1e-8f));

    m_TraceShader.DispatchThreads(width, height);

    gl::Barrier(gl::BarrierType::Storage);

    if (!moving) ++m_Samples;

    present(width);
}
