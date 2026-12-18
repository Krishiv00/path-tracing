#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include "Bvh.hpp"

constexpr int BinCount = 16;
constexpr int MaxSahDepth = 32;
constexpr std::uint32_t ParallelThreshold = 4096;
constexpr float TraversalCost = 1.f;
constexpr float BoundsPadding = 1e-4f;

struct Bounds {
    gl::Vector3f Min{1e30f, 1e30f, 1e30f};
    gl::Vector3f Max{-1e30f, -1e30f, -1e30f};

    void Grow(const gl::Vector3f& p) {
        Min = {std::min(Min.x, p.x), std::min(Min.y, p.y), std::min(Min.z, p.z)};
        Max = {std::max(Max.x, p.x), std::max(Max.y, p.y), std::max(Max.z, p.z)};
    }

    void Grow(const Bounds& other) {
        Min = {std::min(Min.x, other.Min.x), std::min(Min.y, other.Min.y), std::min(Min.z, other.Min.z)};
        Max = {std::max(Max.x, other.Max.x), std::max(Max.y, other.Max.y), std::max(Max.z, other.Max.z)};
    }

    [[nodiscard]]
    float Area() const {
        const gl::Vector3f e = Max - Min;
        return e.x * e.y + e.y * e.z + e.z * e.x;
    }
};

struct BvhPrimitive {
    Bounds Box;
    gl::Vector3f Center;
    std::uint32_t Index;
    bool IsSphere;
};

static float Axis(const gl::Vector3f& v, int axis) {
    return axis == 0 ? v.x : axis == 1 ? v.y : v.z;
}

struct BvhBuilder {
    std::vector<BvhPrimitive>& Primitives;
    std::uint32_t MaxLeafSize;

    void Build(std::vector<BvhNode>& Nodes, std::uint32_t node, std::uint32_t first, std::uint32_t count, int depth, unsigned threads) {
        const auto begin = Primitives.begin() + first;
        const auto end = begin + count;

        Bounds box, centers;
        for (auto it = begin; it != end; ++it) {
            box.Grow(it->Box);
            centers.Grow(it->Center);
        }

        Nodes[node].Min = box.Min;
        Nodes[node].Max = box.Max;

        int bestAxis = -1, bestBin = 0;
        float bestCost = 1e30f;

        auto binOf = [&centers](const BvhPrimitive& prim, int axis) {
            const float min = Axis(centers.Min, axis);
            const float scale = BinCount / (Axis(centers.Max, axis) - min);
            return std::min(BinCount - 1, static_cast<int>((Axis(prim.Center, axis) - min) * scale));
            };

        for (int axis = 0; axis < 3 && count > 1 && depth < MaxSahDepth; ++axis) {
            if (Axis(centers.Max, axis) - Axis(centers.Min, axis) < 1e-6f) continue;

            struct Bin {
                Bounds Box; std::uint32_t Count = 0;
            } bins[BinCount];

            for (auto it = begin; it != end; ++it) {
                Bin& bin = bins[binOf(*it, axis)];
                bin.Box.Grow(it->Box);
                ++bin.Count;
            }

            float rightCost[BinCount]{};
            Bounds right;
            std::uint32_t rightCount = 0;

            for (int i = BinCount - 1; i > 0; --i) {
                right.Grow(bins[i].Box);
                rightCount += bins[i].Count;
                rightCost[i] = rightCount ? right.Area() * rightCount : 0.f;
            }

            Bounds left;
            std::uint32_t leftCount = 0;

            for (int i = 1; i < BinCount; ++i) {
                left.Grow(bins[i - 1].Box);
                leftCount += bins[i - 1].Count;

                if (leftCount == 0 || leftCount == count) continue;

                const float cost = left.Area() * leftCount + rightCost[i];
                if (cost < bestCost) {
                    bestCost = cost;
                    bestAxis = axis;
                    bestBin = i;
                }
            }
        }

        const bool splitPays = bestAxis >= 0 && TraversalCost + bestCost / box.Area() < count;

        auto middle = begin;

        if (count <= MaxLeafSize && !splitPays) {
            middle = std::partition(begin, end, [](const BvhPrimitive& p) { return !p.IsSphere; });

            if (middle == begin || middle == end) {
                Nodes[node].First = first;
                Nodes[node].Count = count | (begin->IsSphere ? SphereCountFlag : 0u);
                return;
            }
        }

        else if (bestAxis >= 0) {
            middle = std::partition(begin, end, [&](const BvhPrimitive& p) { return binOf(p, bestAxis) < bestBin; });
        }

        else {
            const gl::Vector3f e = centers.Max - centers.Min;
            const int axis = e.x > e.y && e.x > e.z ? 0 : e.y > e.z ? 1 : 2;

            middle = begin + count / 2;
            std::nth_element(begin, middle, end, [axis](const BvhPrimitive& a, const BvhPrimitive& b) {
                return Axis(a.Center, axis) < Axis(b.Center, axis);
                });
        }

        const std::uint32_t leftSize = static_cast<std::uint32_t>(middle - begin);
        const std::uint32_t child = static_cast<std::uint32_t>(Nodes.size());

        Nodes.resize(Nodes.size() + 2); // sort siblings next to each other
        Nodes[node].First = child;
        Nodes[node].Count = 0;

        if (threads < 2 || count < ParallelThreshold) {
            Build(Nodes, child, first, leftSize, depth + 1, 1);
            Build(Nodes, child + 1, first + leftSize, count - leftSize, depth + 1, 1);
            return;
        }

        std::vector<BvhNode> right(1);
        std::thread worker([&] {
            Build(right, 0, first + leftSize, count - leftSize, depth + 1, threads / 2);
            });

        Build(Nodes, child, first, leftSize, depth + 1, threads - threads / 2);
        worker.join();

        const std::uint32_t base = static_cast<std::uint32_t>(Nodes.size());
        for (BvhNode& n : right) {
            if (n.Count == 0) n.First += base - 1;
        }

        Nodes[child + 1] = right[0];
        Nodes.insert(Nodes.end(), right.begin() + 1, right.end());
    }
};

std::vector<BvhNode> BuildBvh(const std::vector<BvhItem>& items, std::vector<std::uint32_t>& order, std::uint32_t maxLeafSize, unsigned threads) {
    order.clear();
    if (items.empty()) return {};

    std::vector<BvhPrimitive> primitives;
    primitives.reserve(items.size());

    for (std::uint32_t i = 0; i < items.size(); ++i) {
        const gl::Vector3f pad{BoundsPadding, BoundsPadding, BoundsPadding};
        const Bounds box{items[i].Min - pad, items[i].Max + pad};

        primitives.push_back({box, (box.Min + box.Max) * 0.5f, i, items[i].IsSphere});
    }

    std::vector<BvhNode> nodes(1);
    BvhBuilder builder{primitives, maxLeafSize};
    builder.Build(nodes, 0, 0, static_cast<std::uint32_t>(primitives.size()), 0, std::max(threads, 1u));

    std::vector<std::uint32_t> kindIndex(primitives.size());
    std::uint32_t seen[2]{};
    order.reserve(primitives.size());

    for (std::size_t i = 0; i < primitives.size(); ++i) {
        kindIndex[i] = seen[primitives[i].IsSphere]++;
        order.push_back(primitives[i].Index);
    }

    for (BvhNode& node : nodes) {
        if (node.Count != 0) node.First = kindIndex[node.First];
    }

    return nodes;
}

std::uint32_t PackWideBvh(const std::vector<BvhNode>& nodes, std::uint32_t leafBase, std::vector<WideNode>& out) {
    if (nodes.empty()) return 0;

    const std::uint32_t base = static_cast<std::uint32_t>(out.size());

    std::vector<std::uint32_t> slot(nodes.size(), 0xFFFFFFFFu);
    std::uint32_t interior = 0;

    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].Count == 0) slot[i] = base + interior++;
    }

    auto reference = [&](std::uint32_t i) -> std::uint32_t {
        const BvhNode& node = nodes[i];
        if (node.Count == 0) return slot[i];

        const std::uint32_t count = node.Count & ~SphereCountFlag;

        if (count == 0 || count > RefCountMax || node.First + leafBase >= RefIndexLimit) {
            std::fprintf(stderr, "[BVH] leaf does not fit the GPU reference format (count %u, first %u)\n", count, node.First + leafBase);
            std::abort();
        }

        return RefLeaf | ((node.Count & SphereCountFlag) ? RefSphere : 0u) | (count << RefCountShift) | (node.First + leafBase);
        };

    out.resize(base + interior);

    for (std::size_t i = 0; i < nodes.size(); ++i) {
        const BvhNode& node = nodes[i];
        if (node.Count != 0) continue;

        const BvhNode& left = nodes[node.First];
        const BvhNode& right = nodes[node.First + 1];

        out[slot[i]] = {
            left.Min, reference(node.First), left.Max, 0u,
            right.Min, reference(node.First + 1), right.Max, 0u
        };
    }

    return reference(0);
}
