#include <algorithm>
#include <cmath>

#include "Application.hpp"

static float Dot(gl::Vector3f a, gl::Vector3f b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Application::Application() {
    m_Window.Create(
        1280, 720, "Path Tracing", gl::Mode::Mode3D,
        gl::Style::Default, gl::State::Windowed
    );

    m_Window.SetMouseCaptured(true);
    m_Window.Maximize();

    m_Camera.SetFov(70);
    m_Camera.SetAspect(m_Window.GetAspect());

    // --- load scene ---
    {
        auto quad = [](Model& m, gl::Vector3f a, gl::Vector3f b, gl::Vector3f c, gl::Vector3f d, Material material) {
            m.Triangles.push_back({a, b, c, material});
            m.Triangles.push_back({a, c, d, material});
            };

        Model& floor = m_Scene.Models.emplace_back();
        quad(floor, {0, -1, -6}, {0, -1, 6}, {12, -1, 6}, {12, -1, -6}, {{0.7f, 0.7f, 0.68f}});

        {
            Model& cube = m_Scene.Models.emplace_back();

            const float x0 = 6.5f, x1 = 8, y0 = -1, y1 = 0.5f, z0 = -0.5f, z1 = 1;
            const gl::Vector3f color{0.95f, 0.65f, 0.15f};

            quad(cube, {x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0}, {color});
            quad(cube, {x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}, {color});
            quad(cube, {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}, {color});
            quad(cube, {x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}, {color});
            quad(cube, {x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0}, {color});
        }

        m_Scene.Spheres = {
            {{6, 0, -2.2f}, 1.f, {{0.9f, 0.9f, 0.92f}, 0.f, 0.f}},
            {{5, -0.4f, 2}, 0.6f, {{0.9f, 0.15f, 0.15f}, 0.f, 0.5f}},
            {{5, 2, 0}, 0.6f, {{1.f, 0.9f, 0.75f}, 10.f}}
        };

        m_Camera.SetPosition(gl::Vector3f(-1, 1.5f, 0));
        m_Camera.SetRotation(gl::Vector2f(0, -0.15f));
    }

    m_Renderer = std::make_unique<Rasterizer>();
    m_Renderer->LoadScene(m_Scene);
    m_Gizmo.Load();
}

void Application::HandleEvents() {
    while (const auto event = m_Window.PollEvents()) {
        if (const auto* key = event->GetIf<gl::Event::KeyPressed>()) {
            if (key->Scancode == gl::Keyboard::Scancode::Escape) {
                m_Window.Close();
            }

            else if (key->Scancode == gl::Keyboard::Scancode::F11) {
                m_Window.ToggleFullscreen();
            }

            else if (key->Scancode == gl::Keyboard::Scancode::E) {
                if (!m_Window.IsMouseCaptured()) m_Gizmo.Cycle(m_Scene);
            }

            else if (key->Scancode == gl::Keyboard::Scancode::Tab) {
                m_Window.SetMouseCaptured(!m_Window.IsMouseCaptured());
                m_Gizmo.Release();
                m_Orbiting = false;
            }

            else if (
                key->Scancode == gl::Keyboard::Scancode::Num1 &&
                key->ModControl
            ) {
                if (!dynamic_cast<Rasterizer*>(m_Renderer.get())) {
                    m_Renderer = std::make_unique<Rasterizer>();
                    m_Renderer->LoadScene(m_Scene);
                }
            }

            else if (
                key->Scancode == gl::Keyboard::Scancode::Num2 &&
                key->ModControl
            ) {
                if (!dynamic_cast<PathTracer*>(m_Renderer.get())) {
                    m_Renderer = std::make_unique<PathTracer>();
                    m_Renderer->LoadScene(m_Scene);
                }
            }

            else if (
                key->Scancode == gl::Keyboard::Scancode::Num3 &&
                key->ModControl
            ) {
                if (auto* pathTracer = dynamic_cast<PathTracer*>(m_Renderer.get())) {
                    pathTracer->ToggleDenoiser();
                }
            }

            else if (key->Scancode == gl::Keyboard::Scancode::Num1) {
                m_Gizmo.SetTool(Tool::Move);
            }

            else if (key->Scancode == gl::Keyboard::Scancode::Num2) {
                m_Gizmo.SetTool(Tool::Rotate);
            }

            else if (key->Scancode == gl::Keyboard::Scancode::Num3 && !key->ModControl) {
                m_Gizmo.SetTool(Tool::Scale);
            }
        }

        else if (const auto* moved = event->GetIf<gl::Event::MouseMoved>()) {
            constexpr float sensitivity = 0.0025f; // radians per pixel

            m_Mouse = gl::Vector2f(static_cast<float>(moved->Position.x), static_cast<float>(moved->Position.y));

            if (m_Window.IsMouseCaptured()) {
                m_Camera.Rotate(gl::Vector2f(
                    static_cast<float>(moved->Delta.x) * sensitivity,
                    static_cast<float>(-moved->Delta.y) * sensitivity
                ));
            }

            else if (m_Orbiting) {
                const gl::Vector3f offset = m_Camera.GetPosition() - m_OrbitPivot;
                const float r = Dot(offset, m_Camera.GetRight());
                const float u = Dot(offset, m_Camera.GetUp());
                const float f = Dot(offset, m_Camera.GetForward());

                m_Camera.Rotate(gl::Vector2f(
                    static_cast<float>(moved->Delta.x) * sensitivity,
                    static_cast<float>(-moved->Delta.y) * sensitivity
                ));

                m_Camera.SetPosition(m_OrbitPivot + m_Camera.GetRight() * r + m_Camera.GetUp() * u + m_Camera.GetForward() * f);
            }
        }

        else if (const auto* wheel = event->GetIf<gl::Event::MouseWheelScrolled>()) {
            gl::Vector3f target;
            const float distance = m_Gizmo.Center(m_Scene, target) ? std::sqrt((target - m_Camera.GetPosition()).LengthSquared()) : 0.f;
            const float step = std::max(0.5f, distance * 0.1f);

            m_Camera.Move(m_Camera.GetForward() * (wheel->Delta.y * step));
        }

        else if (const auto* pressed = event->GetIf<gl::Event::MouseButtonPressed>()) {
            if (!m_Window.IsMouseCaptured()) {
                m_Mouse = gl::Vector2f(static_cast<float>(pressed->Position.x), static_cast<float>(pressed->Position.y));

                if (pressed->Button == gl::Mouse::Button::Left) {
                    const auto size = m_Window.GetSize();
                    m_Gizmo.Press(m_Scene, m_Camera, gl::Vector2f(static_cast<float>(size.x), static_cast<float>(size.y)), m_Mouse);
                }

                else if (pressed->Button == gl::Mouse::Button::Right) {
                    if (!m_Gizmo.Center(m_Scene, m_OrbitPivot)) {
                        m_OrbitPivot = m_Camera.GetPosition() + m_Camera.GetForward() * 5.f;
                    }

                    m_Orbiting = true;
                }
            }
        }

        else if (const auto* released = event->GetIf<gl::Event::MouseButtonReleased>()) {
            if (released->Button == gl::Mouse::Button::Left) m_Gizmo.Release();
            if (released->Button == gl::Mouse::Button::Right) m_Orbiting = false;
        }

        else if (const auto* resized = event->GetIf<gl::Event::Resized>()) {
            m_Camera.SetAspect(m_Window.GetAspect());
        }
    }
}

void Application::handleCameraMovement(float deltaTime) {
    const gl::Vector3f forward = m_Camera.GetForward();
    const gl::Vector3f right = m_Camera.GetRight();
    const gl::Vector3f up = gl::Vector3f(0.f, 1.f, 0.f);

    gl::Vector3f move;

    if (gl::Keyboard::IsKeyPressed(gl::Keyboard::Scancode::W)) move += forward;
    if (gl::Keyboard::IsKeyPressed(gl::Keyboard::Scancode::S)) move -= forward;
    if (gl::Keyboard::IsKeyPressed(gl::Keyboard::Scancode::D)) move += right;
    if (gl::Keyboard::IsKeyPressed(gl::Keyboard::Scancode::A)) move -= right;
    if (gl::Keyboard::IsKeyPressed(gl::Keyboard::Scancode::Space)) move += up;
    if (gl::Keyboard::IsKeyPressed(gl::Keyboard::Scancode::LShift)) move -= up;

    if (move.LengthSquared() > 0.f) {
        m_Camera.Move(move.Normalize() * (4.f * deltaTime));
    }
}

void Application::handleObjectMovement(float deltaTime) {
    if (m_Window.IsMouseCaptured()) return;

    gl::Vector3f forward = m_Camera.GetForward();
    forward.y = 0.f;
    forward = forward.Normalize();

    const gl::Vector3f right = m_Camera.GetRight();
    const gl::Vector3f up = gl::Vector3f(0.f, 1.f, 0.f);

    gl::Vector3f move;

    if (gl::Keyboard::IsKeyPressed(gl::Keyboard::Scancode::Up)) move += forward;
    if (gl::Keyboard::IsKeyPressed(gl::Keyboard::Scancode::Down)) move -= forward;
    if (gl::Keyboard::IsKeyPressed(gl::Keyboard::Scancode::Right)) move += right;
    if (gl::Keyboard::IsKeyPressed(gl::Keyboard::Scancode::Left)) move -= right;
    if (gl::Keyboard::IsKeyPressed(gl::Keyboard::Scancode::PageUp)) move += up;
    if (gl::Keyboard::IsKeyPressed(gl::Keyboard::Scancode::PageDown)) move -= up;

    gl::Vector3f offset;
    if (move.LengthSquared() > 0.f) offset = move.Normalize() * (3.f * deltaTime);

    const auto size = m_Window.GetSize();
    const gl::Vector2f screen(static_cast<float>(size.x), static_cast<float>(size.y));

    const bool moved = m_Gizmo.Move(m_Scene, offset);
    const bool dragged = m_Gizmo.Drag(m_Scene, m_Camera, screen, m_Mouse);

    if (moved || dragged) m_Renderer->UpdateScene(m_Scene);
}

void Application::Update() {
    static gl::Clock clock;
    const float deltaTime = clock.Restart();

    handleCameraMovement(deltaTime);
    handleObjectMovement(deltaTime);

    static gl::Profiler profiler(0.5f);
    if (profiler.Tick()) {
        m_Window.SetMetadata("FPS: " + std::to_string(profiler.GetAverageFPS()));
    }
}

void Application::Render() {
    m_Window.Clear();

    m_Renderer->Render(m_Camera);

    if (!m_Window.IsMouseCaptured()) {
        const auto size = m_Window.GetSize();
        m_Gizmo.Draw(m_Scene, m_Camera, gl::Vector2f(static_cast<float>(size.x), static_cast<float>(size.y)), m_Mouse);
    }

    m_Window.Display();
}
