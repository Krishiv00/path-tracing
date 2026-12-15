#include "Application.hpp"

int main() {
    Application app;

    while (app.IsRunning()) {
        app.HandleEvents();
        app.Update();
        app.Render();
    }

    return 0;
}
