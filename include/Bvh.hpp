#pragma once

#include <cstdint>
#include <vector>

#include "Scene.hpp"

constexpr std::uint32_t SphereCountFlag = 0x80000000u;

struct BvhItem {
    gl::Vector3f Min, Max;
    bool IsSphere;
};

extern std::vector<BvhNode> BuildBvh(const std::vector<BvhItem>& items, std::vector<std::uint32_t>& order, std::uint32_t maxLeafSize, unsigned threads);

constexpr std::uint32_t RefLeaf = 0x80000000u;
constexpr std::uint32_t RefSphere = 0x40000000u;
constexpr std::uint32_t RefCountShift = 26u;
constexpr std::uint32_t RefCountMax = 15u;
constexpr std::uint32_t RefIndexLimit = 1u << 26;

struct WideNode {
    gl::Vector3f LeftMin; std::uint32_t LeftRef;
    gl::Vector3f LeftMax; std::uint32_t _pad0;
    gl::Vector3f RightMin; std::uint32_t RightRef;
    gl::Vector3f RightMax; std::uint32_t _pad1;
};

static_assert(sizeof(WideNode) == 64);

extern std::uint32_t PackWideBvh(const std::vector<BvhNode>& nodes, std::uint32_t leafBase, std::vector<WideNode>& out);
