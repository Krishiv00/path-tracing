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

    gl::Window m_Window;
    gl::Camera3D m_Camera;

    Scene m_Scene;

    Gizmo m_Gizmo;
    gl::Vector2f m_Mouse;

    bool m_Orbiting = false;
    gl::Vector3f m_OrbitPivot;

    std::unique_ptr<Renderer> m_Renderer;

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
