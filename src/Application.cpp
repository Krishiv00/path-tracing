#include "Application.hpp"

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

            else if (key->Scancode == gl::Keyboard::Scancode::Tab) {
                m_Window.SetMouseCaptured(!m_Window.IsMouseCaptured());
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
        }

        else if (const auto* moved = event->GetIf<gl::Event::MouseMoved>()) {
            constexpr float sensitivity = 0.0025f; // radians per pixel

            if (m_Window.IsMouseCaptured()) {
                m_Camera.Rotate(gl::Vector2f(
                    static_cast<float>(moved->Delta.x) * sensitivity,
                    static_cast<float>(-moved->Delta.y) * sensitivity
                ));
            }
        }

        else if (const auto* resized = event->GetIf<gl::Event::Resized>()) {
            m_Camera.SetAspect(m_Window.GetAspect());
        }
    }
}

void Application::handleCameraMovement() {
    static gl::Clock clock;
    const float deltaTime = clock.Restart();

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

void Application::Update() {
    handleCameraMovement();

    static gl::Profiler profiler(0.5f);
    if (profiler.Tick()) {
        m_Window.SetMetadata("FPS: " + std::to_string(profiler.GetAverageFPS()));
    }
}

void Application::Render() {
    m_Window.Clear();

    m_Renderer->Render(m_Camera);

    m_Window.Display();
}
