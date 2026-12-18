#pragma once

#include "GLIM/Graphics.hpp"

#include "Scene.hpp"

enum class Tool {
    Move,
    Rotate,
    Scale
};

class Gizmo {
private:
    bool hasSelection(const Scene& scene) const;
    bool hasHandles(const Scene& scene) const;
    void bounds(const Scene& scene, gl::Vector3f& min, gl::Vector3f& max) const;
    float ringRadius(const Scene& scene, gl::Vector3f center) const;
    int pickAxis(const Scene& scene, const gl::Camera3D& camera, gl::Vector2f screen, gl::Vector2f mouse, gl::Vector3f center) const;

    bool rotate(Scene& scene, float angle);
    bool scale(Scene& scene, float delta);
    bool scaleUniform(Scene& scene, const gl::Camera3D& camera, gl::Vector2f screen, gl::Vector2f mouse);

    bool dragging() const {
        return m_Axis >= 0 || m_Uniform;
    }

    gl::Shader m_Shader, m_RingShader;
    gl::VertexArray m_Vertices, m_Rings;

    int m_Selected = 0;
    int m_Axis = -1;
    int m_Sign = 1;
    Tool m_Tool = Tool::Move;
    float m_Grab = 0.f;
    gl::Vector3f m_Pivot;

    bool m_Uniform = false;
    bool m_Locked = false;
    int m_AnchorAxis = -1;
    int m_AnchorSign = 1;
    gl::Vector2f m_PressMouse;
    gl::Vector2f m_LastMouse;
    gl::Vector2f m_DragDirection;

public:
    bool Load();

    void SetTool(Tool tool) {
        m_Tool = tool;
        m_Axis = -1;
        m_Uniform = false;
    }

    bool Center(const Scene& scene, gl::Vector3f& center) const;

    float HalfThickness(const Scene& scene) const;

    int Selected() const {
        return m_Selected;
    }

    void Cycle(const Scene& scene);
    void SelectLast(const Scene& scene);

    bool Delete(Scene& scene);

    void Press(const Scene& scene, const gl::Camera3D& camera, gl::Vector2f screen, gl::Vector2f mouse);
    void Release() {
        m_Axis = -1;
        m_Uniform = false;
    }

    bool Move(Scene& scene, gl::Vector3f offset);
    bool Drag(Scene& scene, const gl::Camera3D& camera, gl::Vector2f screen, gl::Vector2f mouse);

    void Draw(const Scene& scene, const gl::Camera3D& camera, gl::Vector2f screen, gl::Vector2f mouse);
};
