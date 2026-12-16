#include "Application.hpp"

#ifdef _WIN32
// explicitly use the faster GPU
extern "C" {
    __declspec(dllexport) unsigned long NvOptimusEnablement = 1;
    __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

int main() {
    Application app;

    while (app.IsRunning()) {
        app.HandleEvents();
        app.Update();
        app.Render();
    }

    return 0;
}
