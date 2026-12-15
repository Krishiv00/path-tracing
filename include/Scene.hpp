#pragma once

#include <vector>

#include "GLIM/System/Vector3.hpp"

struct Triangle {
    gl::Vector3f A, B, C;
    gl::Vector3f Color;
};

struct Sphere {
    gl::Vector3f Origin;
    gl::Vector3f Color;
    float Radius;
};

struct Model {
    std::vector<Triangle> Triangles;
};

struct Scene {
    std::vector<Model> Models;
    std::vector<Sphere> Spheres;
};
