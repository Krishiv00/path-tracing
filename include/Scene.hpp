#pragma once

#include <vector>

#include "GLIM/System/Vector3.hpp"

struct Material {
    gl::Vector3f Color;
};

struct Triangle {
    gl::Vector3f A, B, C;
    Material Mat;
};

struct Sphere {
    gl::Vector3f Origin;
    float Radius;
    Material Mat;
};

struct Model {
    std::vector<Triangle> Triangles;
};

struct Scene {
    std::vector<Model> Models;
    std::vector<Sphere> Spheres;
};
