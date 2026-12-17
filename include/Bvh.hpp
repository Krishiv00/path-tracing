#pragma once

#include <cstdint>
#include <vector>

#include "Scene.hpp"

constexpr std::uint32_t SphereFlag = 0x80000000u;

struct BvhItem {
    gl::Vector3f Min, Max;
    bool IsSphere;
};

extern std::vector<BvhNode> BuildBvh(const std::vector<BvhItem>& items, std::vector<std::uint32_t>& order, std::uint32_t maxLeafSize, unsigned threads);
