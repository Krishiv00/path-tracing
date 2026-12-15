#pragma once

#include <memory>

#include "GLIM/Graphics.hpp"

#include "Render.hpp"
#include "Scene.hpp"

class Application {
private:
    void handleCameraMovement();

    gl::Window m_Window;
    gl::Camera3D m_Camera;

    Scene m_Scene;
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
