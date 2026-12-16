#include <algorithm>
#include <cmath>
#include <optional>

#include "Gizmo.hpp"

static const gl::Vector3f Axes[3]{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};

constexpr float Pi = 3.14159265f;
constexpr int RingSegments = 96;
constexpr float MinSize = 0.05f;

static float Dot(gl::Vector3f a, gl::Vector3f b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static std::optional<gl::Vector2f> Project(const gl::Camera3D& camera, gl::Vector2f screen, gl::Vector3f p) {
    const glm::vec4 clip = camera.GetVP() * glm::vec4(p.x, p.y, p.z, 1.f);
    if (clip.w < 0.01f) return std::nullopt;

    return gl::Vector2f((clip.x / clip.w + 1.f) * 0.5f * screen.x, (1.f - clip.y / clip.w) * 0.5f * screen.y);
}

static gl::Vector3f MouseRay(const gl::Camera3D& camera, gl::Vector2f screen, gl::Vector2f mouse) {
    const glm::vec4 far = glm::inverse(camera.GetVP()) * glm::vec4(
        mouse.x / screen.x * 2.f - 1.f, 1.f - mouse.y / screen.y * 2.f, 1.f, 1.f
    );

    return (gl::Vector3f(far.x / far.w, far.y / far.w, far.z / far.w) - camera.GetPosition()).Normalize();
}

static std::optional<float> AlongAxis(gl::Vector3f origin, gl::Vector3f direction, gl::Vector3f center, gl::Vector3f axis) {
    const gl::Vector3f w = center - origin;
    const float b = Dot(axis, direction);
    const float denominator = 1.f - b * b;
    if (denominator < 1e-4f) return std::nullopt;

    return (b * Dot(direction, w) - Dot(axis, w)) / denominator;
}

static float SegmentDistance(gl::Vector2f a, gl::Vector2f b, gl::Vector2f p) {
    const float dx = b.x - a.x, dy = b.y - a.y;
    const float mx = p.x - a.x, my = p.y - a.y;
    const float t = std::clamp((mx * dx + my * dy) / std::max(dx * dx + dy * dy, 1.f), 0.f, 1.f);

    return std::hypot(mx - dx * t, my - dy * t);
}

static gl::Vector3f RingPoint(gl::Vector3f center, int axis, float angle, float radius) {
    return center + (Axes[(axis + 1) % 3] * std::cos(angle) + Axes[(axis + 2) % 3] * std::sin(angle)) * radius;
}

static std::optional<float> AngleOnPlane(gl::Vector3f origin, gl::Vector3f direction, gl::Vector3f center, int axis) {
    const float facing = Dot(direction, Axes[axis]);
    if (std::abs(facing) < 1e-4f) return std::nullopt;

    const gl::Vector3f offset = origin + direction * (Dot(center - origin, Axes[axis]) / facing) - center;

    return std::atan2(Dot(offset, Axes[(axis + 2) % 3]), Dot(offset, Axes[(axis + 1) % 3]));
}

static float GizmoLength(const gl::Camera3D& camera, gl::Vector3f center) {
    return 0.15f * std::sqrt((center - camera.GetPosition()).LengthSquared());
}

static float HitTriangle(gl::Vector3f origin, gl::Vector3f direction, const Triangle& tri) {
    const gl::Vector3f edge1 = tri.B - tri.A, edge2 = tri.C - tri.A;
    const gl::Vector3f p = direction.Cross(edge2);
    const float det = Dot(edge1, p);
    if (std::abs(det) < 1e-8f) return -1.f;

    const gl::Vector3f s = origin - tri.A;
    const float u = Dot(s, p) / det;
    const gl::Vector3f q = s.Cross(edge1);
    const float v = Dot(direction, q) / det;

    return u < 0.f || v < 0.f || u + v > 1.f ? -1.f : Dot(edge2, q) / det;
}

static int Count(const Scene& scene) {
    return static_cast<int>(scene.Spheres.size() + scene.Models.size());
}

bool Gizmo::Load() {
    if (!m_Shader.LoadFromFile(
        "Resources/Shaders/gizmo/gizmo.vert",
        "Resources/Shaders/gizmo/gizmo.frag"
    )) return false;

    if (!m_RingShader.LoadFromFile(
        "Resources/Shaders/gizmo/ring.vert",
        "Resources/Shaders/gizmo/ring.frag"
    )) return false;

    m_Vertices = gl::VertexArray(gl::PrimitiveType::Triangles);
    m_Vertices.SetUsage(gl::BufferUsage::Dynamic);

    m_Vertices.PushLayout<float>(3); // a_Position
    m_Vertices.PushLayout<float>(3); // a_Other
    m_Vertices.PushLayout<float>(3); // a_Color
    m_Vertices.PushLayout<float>(4); // a_Shape

    m_Rings = gl::VertexArray(gl::PrimitiveType::Triangles);
    m_Rings.SetUsage(gl::BufferUsage::Dynamic);

    m_Rings.PushLayout<float>(3); // a_Position
    m_Rings.PushLayout<float>(3); // a_Center
    m_Rings.PushLayout<float>(2); // a_Local
    m_Rings.PushLayout<float>(3); // a_Color
    m_Rings.PushLayout<float>(2); // a_Ring

    return true;
}

void Gizmo::Cycle(const Scene& scene) {
    m_Selected = (m_Selected + 1) % Count(scene);
}

bool Gizmo::handles(const Scene& scene) const {
    return m_Tool != Tool::Rotate || m_Selected >= static_cast<int>(scene.Spheres.size());
}

bool Gizmo::Center(const Scene& scene, gl::Vector3f& center) const {
    if (m_Selected < 0) return false;

    gl::Vector3f min, max;
    bounds(scene, min, max);
    center = (min + max) * 0.5f;

    return true;
}

void Gizmo::bounds(const Scene& scene, gl::Vector3f& min, gl::Vector3f& max) const {
    const int spheres = static_cast<int>(scene.Spheres.size());

    if (m_Selected < spheres) {
        const Sphere& sphere = scene.Spheres[spheres - 1 - m_Selected];
        const gl::Vector3f extent{sphere.Radius, sphere.Radius, sphere.Radius};

        min = sphere.Origin - extent;
        max = sphere.Origin + extent;
        return;
    }

    const auto& triangles = scene.Models[m_Selected - spheres].Triangles;
    min = max = triangles.front().A;

    for (const auto& tri : triangles) {
        for (const gl::Vector3f p : {tri.A, tri.B, tri.C}) {
            min = {std::min(min.x, p.x), std::min(min.y, p.y), std::min(min.z, p.z)};
            max = {std::max(max.x, p.x), std::max(max.y, p.y), std::max(max.z, p.z)};
        }
    }
}

float Gizmo::HalfThickness(const Scene& scene) const {
    gl::Vector3f min, max;
    bounds(scene, min, max);

    const gl::Vector3f size = max - min;
    return 0.5f * std::min({size.x, size.y, size.z});
}

float Gizmo::ringRadius(const Scene& scene, gl::Vector3f center) const {
    float farthest = 0.f;

    for (const auto& tri : scene.Models[m_Selected - static_cast<int>(scene.Spheres.size())].Triangles) {
        for (const gl::Vector3f p : {tri.A, tri.B, tri.C}) {
            farthest = std::max(farthest, (p - center).LengthSquared());
        }
    }

    return std::max(std::sqrt(farthest) * 1.05f, 0.1f);
}

int Gizmo::pickAxis(const Scene& scene, const gl::Camera3D& camera, gl::Vector2f screen, gl::Vector2f mouse, gl::Vector3f center) const {
    const auto from = Project(camera, screen, center);
    if (!from) return -1;

    const float length = m_Tool == Tool::Rotate ? ringRadius(scene, center) : GizmoLength(camera, center);

    int best = -1;
    float closest = 10.f; // pixels

    for (int i = 0; i < (m_Tool == Tool::Scale ? 6 : 3); ++i) {
        float distance = 1e30f;

        if (m_Tool == Tool::Rotate) {
            auto previous = Project(camera, screen, RingPoint(center, i, 0.f, length));

            for (int step = 1; step <= RingSegments; ++step) {
                const auto next = Project(camera, screen, RingPoint(center, i, 2.f * Pi * step / RingSegments, length));
                if (previous && next) distance = std::min(distance, SegmentDistance(*previous, *next, mouse));

                previous = next;
            }
        }

        else if (const auto to = Project(camera, screen, center + Axes[i % 3] * (i < 3 ? length : -length))) {
            distance = SegmentDistance(*from, *to, mouse);
        }

        if (distance < closest) {
            closest = distance;
            best = i;
        }
    }

    return best;
}

void Gizmo::Press(const Scene& scene, const gl::Camera3D& camera, gl::Vector2f screen, gl::Vector2f mouse) {
    const gl::Vector3f origin = camera.GetPosition();
    const gl::Vector3f direction = MouseRay(camera, screen, mouse);

    // the handles are on top
    if (m_Selected >= 0 && handles(scene)) {
        gl::Vector3f min, max;
        bounds(scene, min, max);
        const gl::Vector3f center = (min + max) * 0.5f;

        const int handle = pickAxis(scene, camera, screen, mouse, center);
        if (handle >= 0) {
            const int axis = handle % 3;
            const auto start = m_Tool == Tool::Rotate
                ? AngleOnPlane(origin, direction, center, axis)
                : AlongAxis(origin, direction, center, Axes[axis]);

            if (start) {
                m_Axis = axis;
                m_Sign = handle >= 3 ? -1 : 1;
                m_Grab = *start;
                m_Pivot = center;
            }
            return;
        }
    }

    const int spheres = static_cast<int>(scene.Spheres.size());
    float closest = 1e30f;
    m_Selected = -1;

    for (int i = 0; i < spheres; ++i) {
        const Sphere& sphere = scene.Spheres[spheres - 1 - i];
        const gl::Vector3f oc = origin - sphere.Origin;
        const float b = Dot(oc, direction);
        const float discriminant = b * b - Dot(oc, oc) + sphere.Radius * sphere.Radius;
        if (discriminant < 0.f) continue;

        const float t = -b - std::sqrt(discriminant);
        if (t > 0.f && t < closest) {
            closest = t;
            m_Selected = i;
        }
    }

    for (int i = 0; i < static_cast<int>(scene.Models.size()); ++i) {
        for (const auto& tri : scene.Models[i].Triangles) {
            const float t = HitTriangle(origin, direction, tri);
            if (t > 0.f && t < closest) {
                closest = t;
                m_Selected = spheres + i;
            }
        }
    }
}

bool Gizmo::Move(Scene& scene, gl::Vector3f offset) {
    if (m_Selected < 0 || offset.LengthSquared() < 1e-10f) return false;

    const int spheres = static_cast<int>(scene.Spheres.size());

    if (m_Selected < spheres) {
        scene.Spheres[spheres - 1 - m_Selected].Origin += offset;
    }

    else {
        for (auto& tri : scene.Models[m_Selected - spheres].Triangles) {
            tri.A += offset;
            tri.B += offset;
            tri.C += offset;
        }
    }

    return true;
}

bool Gizmo::rotate(Scene& scene, float angle) {
    const int spheres = static_cast<int>(scene.Spheres.size());
    if (m_Selected < spheres || std::abs(angle) < 1e-6f) return false;

    const gl::Vector3f axis = Axes[m_Axis];
    const float c = std::cos(angle), s = std::sin(angle);

    auto turn = [&](gl::Vector3f& p) {
        const gl::Vector3f v = p - m_Pivot;
        p = m_Pivot + v * c + axis.Cross(v) * s + axis * (Dot(axis, v) * (1.f - c));
        };

    for (auto& tri : scene.Models[m_Selected - spheres].Triangles) {
        turn(tri.A);
        turn(tri.B);
        turn(tri.C);
    }

    return true;
}

bool Gizmo::scale(Scene& scene, float delta) {
    const int spheres = static_cast<int>(scene.Spheres.size());

    gl::Vector3f min, max;
    bounds(scene, min, max);

    const gl::Vector3f axis = Axes[m_Axis];
    const float low = Dot(min, axis), high = Dot(max, axis);
    const float extent = high - low;
    if (extent < 1e-4f) return false;

    const bool symmetric = gl::Keyboard::IsKeyPressed(gl::Keyboard::Scancode::LControl);
    const float smallest = m_Selected < spheres ? 2.f * MinSize : MinSize;

    float factor = 1.f + delta * (symmetric ? 2.f : 1.f) / extent;
    factor = extent > smallest ? std::max(factor, smallest / extent) : std::max(factor, 1.f);
    if (std::abs(factor - 1.f) < 1e-6f) return false;

    if (m_Selected < spheres) {
        Sphere& sphere = scene.Spheres[spheres - 1 - m_Selected];

        if (!symmetric) sphere.Origin += axis * (sphere.Radius * (factor - 1.f) * m_Sign);
        sphere.Radius *= factor;
        return true;
    }

    const float anchor = symmetric ? (low + high) * 0.5f : m_Sign > 0 ? low : high;

    auto stretch = [&](gl::Vector3f& p) {
        p += axis * ((Dot(p, axis) - anchor) * (factor - 1.f));
        };

    for (auto& tri : scene.Models[m_Selected - spheres].Triangles) {
        stretch(tri.A);
        stretch(tri.B);
        stretch(tri.C);
    }

    return true;
}

bool Gizmo::Drag(Scene& scene, const gl::Camera3D& camera, gl::Vector2f screen, gl::Vector2f mouse) {
    if (m_Axis < 0 || m_Selected < 0) return false;

    const gl::Vector3f origin = camera.GetPosition();
    const gl::Vector3f direction = MouseRay(camera, screen, mouse);

    if (m_Tool == Tool::Rotate) {
        const auto angle = AngleOnPlane(origin, direction, m_Pivot, m_Axis);
        if (!angle) return false;

        float delta = *angle - m_Grab;
        delta -= 2.f * Pi * std::round(delta / (2.f * Pi));
        m_Grab = *angle;

        return rotate(scene, delta);
    }

    gl::Vector3f min, max;
    bounds(scene, min, max);

    const gl::Vector3f center = m_Tool == Tool::Move ? (min + max) * 0.5f : m_Pivot;

    const auto along = AlongAxis(origin, direction, center, Axes[m_Axis]);
    if (!along) return false;

    if (m_Tool == Tool::Move) return Move(scene, Axes[m_Axis] * (*along - m_Grab));

    const float delta = (*along - m_Grab) * m_Sign;
    m_Grab = *along;

    return scale(scene, delta);
}

void Gizmo::Draw(const Scene& scene, const gl::Camera3D& camera, gl::Vector2f screen, gl::Vector2f mouse) {
    if (m_Selected < 0) return;

    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);

    const float dpi = viewport[3] / screen.y;

    m_Vertices.Clear();
    m_Rings.Clear();

    auto emit = [&](gl::Vector3f at, gl::Vector3f other, gl::Vector3f color, float kind, float corner, float x, float y) {
        m_Vertices.Append(at, other, color, kind, corner, x * dpi, y * dpi);
        };

    auto line = [&](gl::Vector3f a, gl::Vector3f b, gl::Vector3f color, float width) {
        for (const float corner : {0.f, 1.f, 2.f, 0.f, 2.f, 3.f}) {
            const bool start = corner < 2.f;
            emit(start ? a : b, start ? b : a, color, 0.f, corner, width, 0.f);
        }
        };

    auto head = [&](gl::Vector3f from, gl::Vector3f to, gl::Vector3f color) {
        for (const float corner : {0.f, 1.f, 2.f}) emit(to, from, color, 1.f, corner, 14.f, 6.f);
        };

    auto square = [&](gl::Vector3f at, gl::Vector3f color) {
        for (const float corner : {0.f, 1.f, 2.f, 0.f, 2.f, 3.f}) emit(at, at, color, 2.f, corner, 5.f, 0.f);
        };

    auto ring = [&](gl::Vector3f center, int axis, float radius, float margin, gl::Vector3f color, float width) {
        const float extent = radius + margin;
        const float corners[4][2]{{-1.f, -1.f}, {1.f, -1.f}, {1.f, 1.f}, {-1.f, 1.f}};

        for (const int c : {0, 1, 2, 0, 2, 3}) {
            const float x = corners[c][0] * extent, y = corners[c][1] * extent;

            m_Rings.Append(
                center + Axes[(axis + 1) % 3] * x + Axes[(axis + 2) % 3] * y, center,
                gl::Vector2f(x, y), color, radius, width * dpi * 0.5f
            );
        }
        };

    gl::Vector3f min, max;
    bounds(scene, min, max);

    // selection box, one edge for every pair of corners that differ on a single axis
    auto corner = [&](int i) {
        return gl::Vector3f(i & 1 ? max.x : min.x, i & 2 ? max.y : min.y, i & 4 ? max.z : min.z);
        };

    for (int i = 0; i < 8; ++i) {
        for (int bit = 1; bit <= 4; bit <<= 1) {
            if (!(i & bit)) line(corner(i), corner(i | bit), {1.f, 0.6f, 0.1f}, 1.5f);
        }
    }

    if (handles(scene)) {
        const gl::Vector3f center = m_Axis >= 0 && m_Tool == Tool::Rotate ? m_Pivot : (min + max) * 0.5f;
        const int active = m_Axis >= 0 ? m_Axis + (m_Sign < 0 ? 3 : 0) : pickAxis(scene, camera, screen, mouse, center);

        const float distance = std::sqrt((center - camera.GetPosition()).LengthSquared());
        const float length = GizmoLength(camera, center);

        const float radius = m_Tool == Tool::Rotate ? ringRadius(scene, center) : 0.f;

        for (int i = 0; i < (m_Tool == Tool::Scale ? 6 : 3); ++i) {
            const gl::Vector3f color = i == active ? gl::Vector3f{1.f, 0.95f, 0.2f} : Axes[i % 3] * 0.9f;
            const float width = i == active ? 3.f : 2.f;

            if (m_Tool == Tool::Rotate) {
                ring(center, i, radius, 0.03f * distance + 0.05f * radius, color, width);
            }

            else {
                const gl::Vector3f end = center + Axes[i % 3] * (i < 3 ? length : -length);
                line(center, end, color, width);

                if (m_Tool == Tool::Move) head(center, end, color);
                else square(end, color);
            }
        }
    }

    const GLboolean blending = glIsEnabled(GL_BLEND);

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    if (m_Rings.GetVertexCount() > 0) {
        m_RingShader.SetUniform<glm::mat4>("u_VP", camera.GetVP());
        m_RingShader.SetUniform<gl::Vector3f>("u_Eye", camera.GetPosition());
        m_Rings.Draw();
    }

    m_Shader.SetUniform<glm::mat4>("u_VP", camera.GetVP());
    m_Shader.SetUniform<float>("u_Viewport", static_cast<float>(viewport[2]), static_cast<float>(viewport[3]));
    m_Vertices.Draw();

    if (!blending) glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
}
