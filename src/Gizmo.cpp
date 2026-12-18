#include <algorithm>
#include <cmath>
#include <optional>

#include <glm/gtc/matrix_transform.hpp>

#include "Gizmo.hpp"

static const gl::Vector3f Axes[3]{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};

constexpr float Pi = 3.14159265f;
constexpr int RingSegments = 96;
constexpr float MinSize = 0.05f;

constexpr int UniformHandle = 6;
constexpr float UniformPickRadius = 8.f;
constexpr float UniformDrawSize = 7.f;
constexpr float UniformLockDistance = 6.f;
constexpr float UniformSensitivity = 0.005f;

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

static float HandleLength(const gl::Camera3D& camera, gl::Vector3f center) {
    return 0.15f * std::sqrt((center - camera.GetPosition()).LengthSquared());
}

static int SelectableCount(const Scene& scene) {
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

bool Gizmo::hasSelection(const Scene& scene) const {
    return m_Selected >= 0 && m_Selected < SelectableCount(scene);
}

void Gizmo::Cycle(const Scene& scene) {
    if (SelectableCount(scene) == 0) return;

    m_Selected = (m_Selected + 1) % SelectableCount(scene);
}

void Gizmo::SelectLast(const Scene& scene) {
    m_Selected = SelectableCount(scene) - 1;
    m_Axis = -1;
    m_Uniform = false;
}

bool Gizmo::Delete(Scene& scene) {
    if (!hasSelection(scene)) return false;

    const int spheres = static_cast<int>(scene.Spheres.size());

    if (m_Selected < spheres) scene.Spheres.erase(scene.Spheres.begin() + (spheres - 1 - m_Selected));
    else scene.Models.erase(scene.Models.begin() + (m_Selected - spheres));

    m_Selected = -1;
    m_Axis = -1;
    m_Uniform = false;

    return true;
}

bool Gizmo::hasHandles(const Scene& scene) const {
    return m_Tool != Tool::Rotate || m_Selected >= static_cast<int>(scene.Spheres.size());
}

bool Gizmo::Center(const Scene& scene, gl::Vector3f& center) const {
    if (!hasSelection(scene)) return false;

    gl::Vector3f min, max;
    bounds(scene, min, max);
    center = (min + max) * 0.5f;

    return true;
}

void Gizmo::bounds(const Scene& scene, gl::Vector3f& min, gl::Vector3f& max) const {
    min = max = gl::Vector3f();

    const int spheres = static_cast<int>(scene.Spheres.size());

    if (m_Selected < spheres) {
        const Sphere& sphere = scene.Spheres[spheres - 1 - m_Selected];
        const gl::Vector3f extent{sphere.Radius, sphere.Radius, sphere.Radius};

        min = sphere.Origin - extent;
        max = sphere.Origin + extent;
        return;
    }

    scene.Models[m_Selected - spheres].Bounds(min, max);
}

float Gizmo::HalfThickness(const Scene& scene) const {
    gl::Vector3f min, max;
    bounds(scene, min, max);

    const gl::Vector3f size = max - min;
    return 0.5f * std::min({size.x, size.y, size.z});
}

float Gizmo::ringRadius(const Scene& scene, gl::Vector3f center) const {
    const Model& model = scene.Models[m_Selected - static_cast<int>(scene.Spheres.size())];

    return std::max(model.BoundingRadius(center) * 1.05f, 0.1f);
}

int Gizmo::pickAxis(const Scene& scene, const gl::Camera3D& camera, gl::Vector2f screen, gl::Vector2f mouse, gl::Vector3f center) const {
    const auto from = Project(camera, screen, center);
    if (!from) return -1;

    if (m_Tool == Tool::Scale && std::abs(mouse.x - from->x) <= UniformPickRadius && std::abs(mouse.y - from->y) <= UniformPickRadius) {
        return UniformHandle;
    }

    const float length = m_Tool == Tool::Rotate ? ringRadius(scene, center) : HandleLength(camera, center);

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
    if (hasSelection(scene) && hasHandles(scene)) {
        gl::Vector3f min, max;
        bounds(scene, min, max);
        const gl::Vector3f center = (min + max) * 0.5f;

        const int handle = pickAxis(scene, camera, screen, mouse, center);
        if (handle == UniformHandle) {
            m_Uniform = true;
            m_Locked = false;
            m_AnchorAxis = -1;
            m_PressMouse = m_LastMouse = mouse;
            return;
        }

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
        const glm::mat4 toLocal = glm::inverse(scene.Models[i].Transform);
        const gl::Vector3f localOrigin = TransformPoint(toLocal, origin);
        const gl::Vector3f localDirection = TransformVector(toLocal, direction);

        if (scene.Models[i].Raycast(localOrigin, localDirection, closest)) m_Selected = spheres + i;
    }
}

bool Gizmo::Move(Scene& scene, gl::Vector3f offset) {
    if (!hasSelection(scene) || offset.LengthSquared() < 1e-10f) return false;

    const int spheres = static_cast<int>(scene.Spheres.size());

    if (m_Selected < spheres) {
        scene.Spheres[spheres - 1 - m_Selected].Origin += offset;
    }

    else {
        Model& model = scene.Models[m_Selected - spheres];
        model.Transform = glm::translate(glm::mat4(1.f), glm::vec3(offset.x, offset.y, offset.z)) * model.Transform;
    }

    return true;
}

bool Gizmo::rotate(Scene& scene, float angle) {
    const int spheres = static_cast<int>(scene.Spheres.size());
    if (m_Selected < spheres || std::abs(angle) < 1e-6f) return false;

    const glm::vec3 axis(Axes[m_Axis].x, Axes[m_Axis].y, Axes[m_Axis].z);
    const glm::vec3 pivot(m_Pivot.x, m_Pivot.y, m_Pivot.z);

    Model& model = scene.Models[m_Selected - spheres];
    model.Transform = glm::translate(glm::mat4(1.f), pivot)
        * glm::rotate(glm::mat4(1.f), angle, axis)
        * glm::translate(glm::mat4(1.f), -pivot)
        * model.Transform;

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

    const glm::vec3 direction(axis.x, axis.y, axis.z);
    glm::mat4 stretch(1.f);
    stretch[m_Axis][m_Axis] = factor;
    stretch[3] = glm::vec4(direction * (anchor * (1.f - factor)), 1.f);

    Model& model = scene.Models[m_Selected - spheres];
    model.Transform = stretch * model.Transform;

    return true;
}

bool Gizmo::scaleUniform(Scene& scene, const gl::Camera3D& camera, gl::Vector2f screen, gl::Vector2f mouse) {
    const int spheres = static_cast<int>(scene.Spheres.size());

    gl::Vector3f min, max;
    bounds(scene, min, max);

    const gl::Vector3f center = (min + max) * 0.5f;

    float dx = mouse.x - m_LastMouse.x, dy = mouse.y - m_LastMouse.y;
    m_LastMouse = mouse;

    if (!m_Locked) {
        const float px = mouse.x - m_PressMouse.x, py = mouse.y - m_PressMouse.y;
        const float travelled = std::hypot(px, py);
        if (travelled < UniformLockDistance) return false;

        m_DragDirection = gl::Vector2f(px / travelled, py / travelled);
        m_AnchorAxis = -1;

        if (const auto from = Project(camera, screen, center)) {
            const float length = HandleLength(camera, center);
            float strongest = 1e-3f;

            for (int i = 0; i < 3; ++i) {
                const auto to = Project(camera, screen, center + Axes[i] * length);
                if (!to) continue;

                const float score = (to->x - from->x) * m_DragDirection.x + (to->y - from->y) * m_DragDirection.y;
                if (std::abs(score) > strongest) {
                    strongest = std::abs(score);
                    m_AnchorAxis = i;
                    m_AnchorSign = score > 0.f ? 1 : -1;
                }
            }
        }

        m_Locked = true;

        dx = px;
        dy = py;
    }

    const float pixels = dx * m_DragDirection.x + dy * m_DragDirection.y;

    const bool symmetric = gl::Keyboard::IsKeyPressed(gl::Keyboard::Scancode::LControl);

    const gl::Vector3f size = max - min;
    const float extent = std::max({size.x, size.y, size.z});
    if (extent < 1e-4f) return false;

    const float smallest = m_Selected < spheres ? 2.f * MinSize : MinSize;

    float factor = std::exp(pixels * UniformSensitivity);
    factor = extent > smallest ? std::max(factor, smallest / extent) : std::max(factor, 1.f);
    if (std::abs(factor - 1.f) < 1e-6f) return false;

    gl::Vector3f anchor = center;

    if (!symmetric && m_AnchorAxis >= 0) {
        const gl::Vector3f axis = Axes[m_AnchorAxis];
        const float face = m_AnchorSign > 0 ? Dot(min, axis) : Dot(max, axis);

        anchor = center + axis * (face - Dot(center, axis));
    }

    if (m_Selected < spheres) {
        Sphere& sphere = scene.Spheres[spheres - 1 - m_Selected];

        sphere.Origin = anchor + (sphere.Origin - anchor) * factor;
        sphere.Radius *= factor;
        return true;
    }

    glm::mat4 grow(1.f);
    grow[0][0] = grow[1][1] = grow[2][2] = factor;
    grow[3] = glm::vec4(anchor.x * (1.f - factor), anchor.y * (1.f - factor), anchor.z * (1.f - factor), 1.f);

    Model& model = scene.Models[m_Selected - spheres];
    model.Transform = grow * model.Transform;

    return true;
}

bool Gizmo::Drag(Scene& scene, const gl::Camera3D& camera, gl::Vector2f screen, gl::Vector2f mouse) {
    if (!dragging() || !hasSelection(scene)) return false;

    if (m_Uniform) return scaleUniform(scene, camera, screen, mouse);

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
    if (!hasSelection(scene)) return;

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

    auto square = [&](gl::Vector3f at, gl::Vector3f color, float size) {
        for (const float corner : {0.f, 1.f, 2.f, 0.f, 2.f, 3.f}) emit(at, at, color, 2.f, corner, size, 0.f);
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

    if (hasHandles(scene)) {
        const gl::Vector3f center = m_Axis >= 0 && m_Tool == Tool::Rotate ? m_Pivot : (min + max) * 0.5f;
        const int active = m_Uniform ? UniformHandle
            : m_Axis >= 0 ? m_Axis + (m_Sign < 0 ? 3 : 0)
            : pickAxis(scene, camera, screen, mouse, center);
        const bool uniform = active == UniformHandle;

        const float distance = std::sqrt((center - camera.GetPosition()).LengthSquared());
        const float length = HandleLength(camera, center);

        const float radius = m_Tool == Tool::Rotate ? ringRadius(scene, center) : 0.f;

        for (int i = 0; i < (m_Tool == Tool::Scale ? 6 : 3); ++i) {
            const bool lit = i == active || uniform;
            const gl::Vector3f color = lit ? gl::Vector3f{1.f, 0.95f, 0.2f} : Axes[i % 3] * 0.9f;
            const float width = lit ? 3.f : 2.f;

            if (m_Tool == Tool::Rotate) {
                ring(center, i, radius, 0.03f * distance + 0.05f * radius, color, width);
            }

            else {
                const gl::Vector3f end = center + Axes[i % 3] * (i < 3 ? length : -length);
                line(center, end, color, width);

                if (m_Tool == Tool::Move) head(center, end, color);
                else square(end, color, 5.f);
            }
        }

        if (m_Tool == Tool::Scale) {
            square(center, uniform ? gl::Vector3f{1.f, 0.95f, 0.2f} : gl::Vector3f{0.85f, 0.85f, 0.85f}, UniformDrawSize);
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
