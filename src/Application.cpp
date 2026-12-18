#include <algorithm>
#include <cmath>

#include "Application.hpp"

Application::Application() {
    m_Window.Create(
        1280, 720, "Path Tracing", gl::Mode::Mode3D,
        gl::Style::Default, gl::State::Windowed
    );

    m_Window.SetMouseCaptured(true);
    m_Window.Maximize();

    m_Camera.SetFov(gl::Degrees(60.f));
    m_Camera.SetAspect(m_Window.GetAspect());

    // --- load scene ---
    {
        auto quad = [](
            Model& model,
            gl::Vector3f a, gl::Vector3f b,
            gl::Vector3f c, gl::Vector3f d,
            Material material
        ) {
            model.Triangles.push_back({a, b, c, material});
            model.Triangles.push_back({a, c, d, material});
            };

        auto box = [&quad](Model& model,
            float x0, float y0, float z0,
            float x1, float y1, float z1,
            Material material
        ) {
            quad(model, {x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0}, material);
            quad(model, {x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}, material);
            quad(model, {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}, material);
            quad(model, {x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}, material);
            quad(model, {x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0}, material);
            quad(model, {x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1}, material);
            };

        constexpr float Floor = -1.2f;
        m_Scene.Models.reserve(m_Scene.Models.size() + 3);

        Model& room = m_Scene.Models.emplace_back();
        Model& platform = m_Scene.Models.emplace_back();
        Model& cube = m_Scene.Models.emplace_back();

        const Material floorMat{{0.66f, 0.64f, 0.59f}};
        const Material backWallMat{{0.72f, 0.69f, 0.62f}};
        const Material warmWallMat{{0.62f, 0.31f, 0.23f}};
        const Material coolWallMat{{0.25f, 0.40f, 0.52f}};
        const Material platformMat{{0.72f, 0.72f, 0.69f}};

        // floor
        quad(room, {1.5f, Floor, -3.1f}, {1.5f, Floor, 3.1f}, {6.5f, Floor, 3.1f}, {6.5f, Floor, -3.1f}, floorMat);
        quad(room, {6.5f, Floor, -3.1f}, {6.5f, Floor, 3.1f}, {6.5f, 3.0f, 3.1f}, {6.5f, 3.0f, -3.1f}, backWallMat);
        quad(room, {1.5f, Floor, -3.1f}, {6.5f, Floor, -3.1f}, {6.5f, 3.0f, -3.1f}, {1.5f, 3.0f, -3.1f}, warmWallMat);
        quad(room, {6.5f, Floor, 3.1f}, {1.5f, Floor, 3.1f}, {1.5f, 3.0f, 3.1f}, {6.5f, 3.0f, 3.1f}, coolWallMat);

        // platform
        box(platform, 3.85f, Floor, -1.95f, 5.55f, -0.95f, 1.95f, platformMat);

        const Material areaLight{{1.0f, 0.91f, 0.78f}, 10.0f};
        quad(room, {3.35f, 2.75f, -1.45f}, {5.55f, 2.75f, -1.45f}, {5.55f, 2.75f, 1.45f}, {3.35f, 2.75f, 1.45f}, areaLight);

        room.Build();
        platform.Build();
        cube.Build();
        m_Sky = false;

        m_Camera.SetPosition(gl::Vector3f(0.05f, 0.85f, 0.0f));
        m_Camera.SetRotation(gl::Radians(0.0f), gl::Radians(-0.16f));
    }

    m_Renderer = std::make_unique<Rasterizer>();
    m_Renderer->SetSky(m_Sky);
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
                if (!m_Window.IsMouseCaptured()) {
                    m_Gizmo.Cycle(m_Scene);
                    if (key->ModControl) focusSelection();
                }
            }

            else if (key->Scancode == gl::Keyboard::Scancode::Delete) {
                if (!m_Window.IsMouseCaptured() && m_Gizmo.Delete(m_Scene)) {
                    m_Renderer->UpdateScene(m_Scene);
                }
            }

            else if (key->Scancode == gl::Keyboard::Scancode::Tab) {
                m_Window.SetMouseCaptured(!m_Window.IsMouseCaptured());
                m_Gizmo.Release();
                m_Orbiting = false;
                stopCameraMotion();
            }

            else if (
                key->Scancode == gl::Keyboard::Scancode::Num1 &&
                key->ModControl
            ) {
                if (!dynamic_cast<Rasterizer*>(m_Renderer.get())) {
                    m_Renderer = std::make_unique<Rasterizer>();
                    m_Renderer->SetSky(m_Sky);
                    m_Renderer->LoadScene(m_Scene);
                }
            }

            else if (
                key->Scancode == gl::Keyboard::Scancode::Num2 &&
                key->ModControl
            ) {
                if (!dynamic_cast<PathTracer*>(m_Renderer.get())) {
                    m_Renderer = std::make_unique<PathTracer>();
                    m_Renderer->SetSky(m_Sky);
                    m_Renderer->LoadScene(m_Scene);
                }
            }

            else if (
                key->Scancode == gl::Keyboard::Scancode::Num3 &&
                key->ModControl
            ) {
                m_Sky = !m_Sky;
                m_Renderer->SetSky(m_Sky);
            }

            else if (key->Scancode == gl::Keyboard::Scancode::Num1) {
                m_Gizmo.SetTool(Tool::Move);
            }

            else if (key->Scancode == gl::Keyboard::Scancode::Num2) {
                m_Gizmo.SetTool(Tool::Rotate);
            }

            else if (key->Scancode == gl::Keyboard::Scancode::Num3) {
                m_Gizmo.SetTool(Tool::Scale);
            }
        }

        else if (const auto* moved = event->GetIf<gl::Event::MouseMoved>()) {
            constexpr gl::Angle Sensitivity = gl::Radians(0.0025f); // per pixel

            m_Mouse = gl::Vector2f(static_cast<float>(moved->Position.x), static_cast<float>(moved->Position.y));

            if (m_Orbiting) {
                m_PendingYaw += Sensitivity * static_cast<float>(moved->Delta.x);
                m_PendingPitch += Sensitivity * static_cast<float>(-moved->Delta.y);
            }

            else if (m_Window.IsMouseCaptured()) {
                m_Camera.Rotate(
                    Sensitivity * static_cast<float>(moved->Delta.x),
                    Sensitivity * static_cast<float>(-moved->Delta.y)
                );
            }
        }

        else if (const auto* wheel = event->GetIf<gl::Event::MouseWheelScrolled>()) {
            if (m_Window.IsMouseCaptured() && !m_Orbiting) {
                m_Camera.Move(m_Camera.GetForward() * (wheel->Delta.y * 0.5f));
            }

            else {
                m_ZoomTarget = cameraPivot();
                m_PendingZoom += wheel->Delta.y;
            }
        }

        else if (const auto* pressed = event->GetIf<gl::Event::MouseButtonPressed>()) {
            if (!m_Window.IsMouseCaptured()) {
                m_Mouse = gl::Vector2f(static_cast<float>(pressed->Position.x), static_cast<float>(pressed->Position.y));

                if (pressed->Button == gl::Mouse::Button::Left) {
                    const auto size = m_Window.GetSize();
                    m_PendingPan = gl::Vector3f();

                    const int previous = m_Gizmo.Selected();
                    m_Gizmo.Press(m_Scene, m_Camera, gl::Vector2f(static_cast<float>(size.x), static_cast<float>(size.y)), m_Mouse);

                    if (gl::Keyboard::IsKeyPressed(gl::Keyboard::Scancode::LControl) && m_Gizmo.Selected() != previous) focusSelection();
                }

                else if (pressed->Button == gl::Mouse::Button::Right) {
                    stopCameraMotion();
                    m_OrbitPivot = cameraPivot();

                    m_Orbiting = true;
                    m_Window.SetMouseCaptured(true);
                }
            }
        }

        else if (const auto* released = event->GetIf<gl::Event::MouseButtonReleased>()) {
            if (released->Button == gl::Mouse::Button::Left) m_Gizmo.Release();

            if (released->Button == gl::Mouse::Button::Right && m_Orbiting) {
                m_Orbiting = false;
                m_Window.SetMouseCaptured(false);
            }
        }

        else if (event->GetIf<gl::Event::FocusLost>()) {
            m_Window.SetFramerateLimit(30);
        }

        else if (event->GetIf<gl::Event::FocusGained>()) {
            m_Window.SetFramerateLimit(0);
        }

        else if (const auto* resized = event->GetIf<gl::Event::Resized>()) {
            if (resized->Size.y > 0) {
                m_Camera.SetAspect(m_Window.GetAspect());
            }
        }

        else if (const auto* dropped = event->GetIf<gl::Event::Dropped>()) {
            constexpr float DropDistance = 4.f, DropSize = 2.f, DropGap = 2.5f;
            constexpr float FloorHeight = -1.f;

            gl::Vector3f forward = m_Camera.GetForward();
            forward.y = 0.f;
            forward = forward.LengthSquared() > 1e-4f ? forward.Normalize() : gl::Vector3f(1.f, 0.f, 0.f);

            const gl::Vector3f right = m_Camera.GetRight();
            const float count = static_cast<float>(dropped->Files.size());

            float slot = 0.f;
            bool added = false;

            m_Window.SetMetadata("Loading...");

            for (const auto& file : dropped->Files) {
                Model model;
                if (!LoadModel(file, model)) continue;

                gl::Vector3f anchor = m_Camera.GetPosition() + forward * DropDistance + right * ((slot - (count - 1.f) * 0.5f) * DropGap);
                anchor.y = FloorHeight;

                FitModel(model, anchor, DropSize);
                model.Build();
                m_Scene.Models.push_back(std::move(model));

                ++slot;
                added = true;
            }

            if (added) {
                m_Gizmo.SelectLast(m_Scene);
                m_Renderer->UpdateScene(m_Scene);
                focusSelection();
            }
        }
    }
}

void Application::stopCameraMotion() {
    m_PendingYaw = m_PendingPitch = gl::Angle();
    m_PendingZoom = 0.f;
    m_PendingPan = gl::Vector3f();
}

void Application::focusSelection() {
    stopCameraMotion();
    m_Velocity = gl::Vector3f();

    gl::Vector3f center;
    if (!m_Gizmo.Center(m_Scene, center)) return;

    const float current = std::sqrt((center - m_Camera.GetPosition()).LengthSquared());
    const float distance = std::max(current, m_Gizmo.HalfThickness(m_Scene) + 0.3f);

    m_PendingPan = center - m_Camera.GetForward() * distance - m_Camera.GetPosition();
    m_FocusDistance = distance;
}

gl::Vector3f Application::cameraPivot() {
    gl::Vector3f center;

    if (m_Gizmo.Center(m_Scene, center) && (center - m_Camera.GetPosition()).Dot(m_Camera.GetForward()) > 0.f) {
        m_FocusDistance = std::sqrt((center - m_Camera.GetPosition()).LengthSquared());
        m_MinZoomDistance = m_Gizmo.HalfThickness(m_Scene) + 0.3f;
        return center;
    }

    m_MinZoomDistance = 0.3f;
    return m_Camera.GetPosition() + m_Camera.GetForward() * m_FocusDistance;
}

void Application::updateEditorCamera(float deltaTime) {
    constexpr float OrbitResponse = 22.f;
    constexpr float ZoomResponse = 14.f;
    constexpr float ZoomPerNotch = 0.85f;

    auto smoothing = [deltaTime](float response) { return 1.f - std::exp(-response * deltaTime); };

    if (m_PendingYaw != gl::Angle() || m_PendingPitch != gl::Angle()) {
        float k = smoothing(OrbitResponse);
        if (std::hypot(m_PendingYaw.AsRadians(), m_PendingPitch.AsRadians()) < 5e-4f) k = 1.f;

        const gl::Vector3f offset = m_Camera.GetPosition() - m_OrbitPivot;
        const float r = offset.Dot(m_Camera.GetRight());
        const float u = offset.Dot(m_Camera.GetUp());
        const float f = offset.Dot(m_Camera.GetForward());

        m_Camera.Rotate(m_PendingYaw * k, m_PendingPitch * k);
        m_Camera.SetPosition(m_OrbitPivot + m_Camera.GetRight() * r + m_Camera.GetUp() * u + m_Camera.GetForward() * f);

        m_PendingYaw *= 1.f - k;
        m_PendingPitch *= 1.f - k;
    }

    if (m_PendingPan.LengthSquared() > 0.f) {
        float k = smoothing(10.f);
        if (m_PendingPan.LengthSquared() < 1e-6f) k = 1.f;

        m_Camera.Move(m_PendingPan * k);
        m_PendingPan = m_PendingPan * (1.f - k);
    }

    if (m_PendingZoom != 0.f) {
        float k = smoothing(ZoomResponse);
        if (std::abs(m_PendingZoom) < 0.01f) k = 1.f;

        const gl::Vector3f offset = m_Camera.GetPosition() - m_ZoomTarget;
        const float distance = std::sqrt(offset.LengthSquared());
        float factor = std::pow(ZoomPerNotch, m_PendingZoom * k);

        if (factor < 1.f) factor = std::max(factor, std::min(1.f, m_MinZoomDistance / std::max(distance, 1e-4f)));

        m_Camera.SetPosition(m_ZoomTarget + offset * factor);
        m_PendingPan = m_PendingPan * factor;
        m_FocusDistance = std::max(distance * factor, m_MinZoomDistance);

        m_PendingZoom *= 1.f - k;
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

    gl::Vector3f wanted;
    if (move.LengthSquared() > 0.f) wanted = move.Normalize() * 4.f;

    if (wanted.LengthSquared() > 0.f) m_PendingPan = gl::Vector3f();

    m_Velocity += (wanted - m_Velocity) * (1.f - std::exp(-12.f * deltaTime));
    if (wanted.LengthSquared() == 0.f && m_Velocity.LengthSquared() < 1e-3f) m_Velocity = gl::Vector3f();

    if (m_Velocity.LengthSquared() > 0.f) m_Camera.Move(m_Velocity * deltaTime);

    updateEditorCamera(deltaTime);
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

    if (moved || dragged) m_Renderer->UpdateTransforms(m_Scene);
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

    if (!m_Window.IsMouseCaptured() || m_Orbiting) {
        const auto size = m_Window.GetSize();
        m_Gizmo.Draw(m_Scene, m_Camera, gl::Vector2f(static_cast<float>(size.x), static_cast<float>(size.y)), m_Mouse);
    }

    m_Window.Display();
}
