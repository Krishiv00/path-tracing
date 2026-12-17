#pragma once

#include <memory>

#include "GLIM/Graphics.hpp"

#include "Gizmo.hpp"
#include "Render.hpp"
#include "Scene.hpp"

class Application {
private:
    void handleCameraMovement(float deltaTime);
    void handleObjectMovement(float deltaTime);
    void updateEditorCamera(float deltaTime);
    void stopCameraMotion();
    void focusSelection();
    gl::Vector3f cameraPivot();

    gl::Window m_Window;
    gl::Camera3D m_Camera;

    Scene m_Scene;

    Gizmo m_Gizmo;
    gl::Vector2f m_Mouse;

    bool m_Orbiting = false;
    gl::Vector3f m_OrbitPivot;

    float m_PendingYaw = 0.f;
    float m_PendingPitch = 0.f;
    float m_PendingZoom = 0.f;
    gl::Vector3f m_ZoomTarget;
    gl::Vector3f m_Velocity;
    gl::Vector3f m_PendingPan;
    float m_FocusDistance = 6.f;
    float m_MinZoomDistance = 0.3f;

    std::unique_ptr<Renderer> m_Renderer;
    bool m_Sky = true;

public:
    Application();

    void HandleEvents();
    void Update();
    void Render();

    [[nodiscard]]
    bool IsRunning() const {
        return m_Window.IsOpen();
    }
};
