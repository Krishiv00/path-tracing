#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <limits>
#include <thread>

#include "GLIM/Graphics/Model.hpp"

#include "GLIM/System/Clock.hpp"

#include <vector>

#include "Bvh.hpp"
#include "Scene.hpp"

constexpr float EmissionScale = 10.f;
constexpr float MaxShininess = 1000.f;
constexpr float DefaultColor = 0.8f;
constexpr float DefaultIor = 1.5f;

std::uint32_t TextureLibrary::Add(const std::filesystem::path& path, bool normal) {
    if (path.empty()) return NoTexture;

    for (std::uint32_t i = 0; i < Sources.size(); ++i) {
        if (Sources[i].Path == path && Sources[i].Normal == normal) return i;
    }

    Sources.push_back({path, normal});
    return static_cast<std::uint32_t>(Sources.size() - 1);
}

static std::string Lower(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

static std::filesystem::path FindTexture(const std::filesystem::path& path, const std::filesystem::path& root) {
    namespace fs = std::filesystem;
    std::error_code error;

    if (path.empty() || fs::is_regular_file(path, error)) return path;

    const std::string name = Lower(path.filename().string());
    const std::string stem = Lower(path.stem().string());

    std::vector<std::string> formats{".png", ".jpg", ".jpeg", ".tga", ".bmp"};
    std::filesystem::path stemMatch;

    int visited = 0;
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, error), end; !error && it != end && visited < 20000; it.increment(error), ++visited) {
        if (!it->is_regular_file(error)) continue;

        const std::string candidate = Lower(it->path().filename().string());
        if (candidate == name) return it->path();

        if (stemMatch.empty() && Lower(it->path().stem().string()) == stem && std::find(formats.begin(), formats.end(), Lower(it->path().extension().string())) != formats.end()) {
            stemMatch = it->path();
        }
    }

    if (stemMatch.empty()) std::fprintf(stderr, "[TEXTURE WARNING] %s not found near the model\n", path.string().c_str());
    return stemMatch;
}

static Material ConvertMaterial(const gl::Model::Material* source, TextureLibrary& textures, const std::filesystem::path& root) {
    auto addMap = [&](const std::filesystem::path& path, bool normal) {
        return textures.Add(FindTexture(path, root), normal);
        };

    Material material;
    material.Color = {DefaultColor, DefaultColor, DefaultColor};

    if (!source) return material;
    const gl::Model::Material& file = *source;

    material.Color = file.Diffuse;
    material.Transmission = std::clamp(1.f - file.Opacity, 0.f, 1.f);
    material.Ior = file.IndexOfRefraction > 1.f ? file.IndexOfRefraction : DefaultIor;

    material.DiffuseMap = addMap(file.DiffuseMap, false);
    material.RoughnessMap = addMap(file.RoughnessMap, false);
    material.MetallicMap = addMap(file.MetallicMap, false);

    material.NormalMap = addMap(file.NormalMap.empty() ? file.BumpMap : file.NormalMap, true);

    const float glow = std::max({file.Emission.x, file.Emission.y, file.Emission.z});
    const bool black = std::max({material.Color.x, material.Color.y, material.Color.z}) <= 0.f;

    if (glow > 0.f) {
        material.Color = file.Emission * (1.f / glow);
        material.Emission = glow * EmissionScale;
        material.DiffuseMap = NoTexture;
    }

    else if (black && (material.DiffuseMap != NoTexture || material.Transmission > 0.f)) {
        material.Color = {1.f, 1.f, 1.f};
    }

    if (file.Roughness) material.Roughness = std::clamp(*file.Roughness, 0.f, 1.f);
    else if (material.RoughnessMap != NoTexture) material.Roughness = 1.f;
    else material.Roughness = 1.f - std::sqrt(std::clamp(file.Shininess / MaxShininess, 0.f, 1.f));

    if (file.Metallic) material.Metallic = std::clamp(*file.Metallic, 0.f, 1.f);
    else if (material.MetallicMap != NoTexture) material.Metallic = 1.f;

    return material;
}

bool LoadModel(const std::filesystem::path& filepath, Model& model, TextureLibrary& textures) {
    gl::Model source;
    if (!source.LoadFromFile(filepath)) return false;

    model.Name = source.GetName();
    model.Triangles.reserve(source.GetTriangleCount());

    for (const auto& mesh : source.GetMeshes()) {
        const Material material = ConvertMaterial(source.GetMaterial(mesh), textures, filepath.has_parent_path() ? filepath.parent_path() : std::filesystem::path("."));

        for (std::size_t i = 0; i + 2 < mesh.Indices.size(); i += 3) {
            const auto& a = mesh.Vertices[mesh.Indices[i]];
            const auto& b = mesh.Vertices[mesh.Indices[i + 1]];
            const auto& c = mesh.Vertices[mesh.Indices[i + 2]];

            model.Triangles.push_back({
                a.Position, b.Position, c.Position, material,
                a.Normal, b.Normal, c.Normal,
                a.TexCoord, b.TexCoord, c.TexCoord
            });
        }
    }

    return !model.Triangles.empty();
}

void FitModel(Model& model, gl::Vector3f anchor, float size) {
    if (model.Triangles.empty()) return;

    gl::Vector3f min = model.Triangles.front().A, max = min;

    for (const auto& tri : model.Triangles) {
        for (const gl::Vector3f p : {tri.A, tri.B, tri.C}) {
            min = {std::min(min.x, p.x), std::min(min.y, p.y), std::min(min.z, p.z)};
            max = {std::max(max.x, p.x), std::max(max.y, p.y), std::max(max.z, p.z)};
        }
    }

    const float longest = std::max({max.x - min.x, max.y - min.y, max.z - min.z});
    if (longest <= 0.f) return;

    const float scale = size / longest;
    const gl::Vector3f bottom((min.x + max.x) * 0.5f, min.y, (min.z + max.z) * 0.5f);

    for (auto& tri : model.Triangles) {
        for (gl::Vector3f* p : {&tri.A, &tri.B, &tri.C}) *p = (*p - bottom) * scale + anchor;
    }
}

static gl::Vector3f ComponentMin(gl::Vector3f a, gl::Vector3f b) {
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
}

static gl::Vector3f ComponentMax(gl::Vector3f a, gl::Vector3f b) {
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}

void Model::Build() {
    gl::Clock clock;

    std::vector<BvhItem> items;
    items.reserve(Triangles.size());

    for (const auto& tri : Triangles) {
        items.push_back({ComponentMin(ComponentMin(tri.A, tri.B), tri.C), ComponentMax(ComponentMax(tri.A, tri.B), tri.C), false});
    }

    std::vector<std::uint32_t> order;
    Nodes = BuildBvh(items, order, 8, std::thread::hardware_concurrency());

    std::vector<Triangle> ordered;
    ordered.reserve(Triangles.size());
    for (const std::uint32_t i : order) ordered.push_back(Triangles[i]);
    Triangles = std::move(ordered);

    EmissiveTriangles.clear();
    for (std::uint32_t i = 0; i < Triangles.size(); ++i) {
        if (Triangles[i].Mat.Emission > 0.f) EmissiveTriangles.push_back(i);
    }

    m_BoundsKey = m_RadiusKey = glm::mat4(0.f);

    std::printf("[BVH] %s: %zu triangles, %zu nodes | built in %.2f ms\n", Name.empty() ? "model" : Name.c_str(), Triangles.size(), Nodes.size(), clock.GetElapsedTime() * 1000.f);
    std::fflush(stdout);
}

template<typename CanImprove, typename Visit>
static void Search(const Model& model, CanImprove canImprove, Visit visit) {
    if (model.Nodes.empty()) return;

    const glm::mat4& m = model.Transform;
    std::vector<std::uint32_t> stack{0u};

    while (!stack.empty()) {
        const BvhNode& node = model.Nodes[stack.back()];
        stack.pop_back();

        // world box of the node
        const gl::Vector3f center = TransformPoint(m, (node.Min + node.Max) * 0.5f);
        const gl::Vector3f half = (node.Max - node.Min) * 0.5f;
        const gl::Vector3f extent(
            std::abs(m[0][0]) * half.x + std::abs(m[1][0]) * half.y + std::abs(m[2][0]) * half.z,
            std::abs(m[0][1]) * half.x + std::abs(m[1][1]) * half.y + std::abs(m[2][1]) * half.z,
            std::abs(m[0][2]) * half.x + std::abs(m[1][2]) * half.y + std::abs(m[2][2]) * half.z
        );

        if (!canImprove(center - extent, center + extent)) continue;

        if (node.Count == 0) {
            stack.push_back(node.First);
            stack.push_back(node.First + 1);
            continue;
        }

        for (std::uint32_t i = node.First; i < node.First + node.Count; ++i) {
            const Triangle& tri = model.Triangles[i];
            for (const gl::Vector3f p : {tri.A, tri.B, tri.C}) visit(TransformPoint(m, p));
        }
    }
}

void Model::Bounds(gl::Vector3f& min, gl::Vector3f& max) const {
    if (m_BoundsKey != Transform && !Triangles.empty()) {
        m_Min = m_Max = TransformPoint(Transform, Triangles.front().A);

        Search(*this,
            [this](gl::Vector3f lo, gl::Vector3f hi) {
                return lo.x < m_Min.x || lo.y < m_Min.y || lo.z < m_Min.z || hi.x > m_Max.x || hi.y > m_Max.y || hi.z > m_Max.z;
            },
            [this](gl::Vector3f p) {
                m_Min = ComponentMin(m_Min, p);
                m_Max = ComponentMax(m_Max, p);
            });

        m_BoundsKey = Transform;
    }

    min = m_Min;
    max = m_Max;
}

float Model::BoundingRadius(gl::Vector3f center) const {
    if (m_RadiusKey != Transform || m_RadiusCenter != center) {
        float farthest = 0.f;

        Search(*this,
            [&](gl::Vector3f lo, gl::Vector3f hi) {
                const gl::Vector3f corner(
                    std::max(std::abs(lo.x - center.x), std::abs(hi.x - center.x)),
                    std::max(std::abs(lo.y - center.y), std::abs(hi.y - center.y)),
                    std::max(std::abs(lo.z - center.z), std::abs(hi.z - center.z))
                );
                return corner.LengthSquared() > farthest;
            },
            [&](gl::Vector3f p) { farthest = std::max(farthest, (p - center).LengthSquared()); });

        m_Radius = std::sqrt(farthest);
        m_RadiusKey = Transform;
        m_RadiusCenter = center;
    }

    return m_Radius;
}

bool Model::Raycast(gl::Vector3f origin, gl::Vector3f direction, float& t) const {
    if (Nodes.empty()) return false;

    constexpr float Miss = std::numeric_limits<float>::max();

    auto inverse = [](float d) { return 1.f / (d == 0.f ? 1e-12f : d); };
    const gl::Vector3f invDirection(inverse(direction.x), inverse(direction.y), inverse(direction.z));

    auto distanceTo = [&](const BvhNode& node) {
        const float x0 = (node.Min.x - origin.x) * invDirection.x, x1 = (node.Max.x - origin.x) * invDirection.x;
        const float y0 = (node.Min.y - origin.y) * invDirection.y, y1 = (node.Max.y - origin.y) * invDirection.y;
        const float z0 = (node.Min.z - origin.z) * invDirection.z, z1 = (node.Max.z - origin.z) * invDirection.z;

        const float near = std::max({std::min(x0, x1), std::min(y0, y1), std::min(z0, z1), 0.f});
        const float far = std::min({std::max(x0, x1), std::max(y0, y1), std::max(z0, z1)});

        return near <= far ? near : Miss;
        };

    if (distanceTo(Nodes[0]) >= t) return false;

    std::vector<std::uint32_t> stack{0u};
    bool hit = false;

    while (!stack.empty()) {
        const BvhNode& node = Nodes[stack.back()];
        stack.pop_back();

        if (node.Count == 0) {
            const float left = distanceTo(Nodes[node.First]), right = distanceTo(Nodes[node.First + 1]);

            // the nearer child goes on last so it is visited first
            if (left < right) {
                if (right < t) stack.push_back(node.First + 1);
                if (left < t) stack.push_back(node.First);
            }

            else {
                if (left < t) stack.push_back(node.First);
                if (right < t) stack.push_back(node.First + 1);
            }

            continue;
        }

        for (std::uint32_t i = node.First; i < node.First + node.Count; ++i) {
            const Triangle& tri = Triangles[i];
            const gl::Vector3f edge1 = tri.B - tri.A, edge2 = tri.C - tri.A;

            const gl::Vector3f p = direction.Cross(edge2);
            const float det = edge1.Dot(p);
            if (std::abs(det) < 1e-8f) continue;

            const gl::Vector3f s = origin - tri.A;
            const float u = s.Dot(p) / det;
            if (u < 0.f || u > 1.f) continue;

            const gl::Vector3f q = s.Cross(edge1);
            const float v = direction.Dot(q) / det;
            if (v < 0.f || u + v > 1.f) continue;

            const float distance = edge2.Dot(q) / det;

            if (distance > 0.f && distance < t) {
                t = distance;
                hit = true;
            }
        }
    }

    return hit;
}
