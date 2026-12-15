#pragma once
#include "core/body.hpp"
#include "core/wall_graph.hpp"

namespace sketchy {
struct WallAxis {
    Vec3 start, end, dir;
    double length{}, right{}, left{};
};

// World-space floor corners in counterclockwise order from start-right.
using WallQuad = std::array<Vec3, 4>;

struct WallTeeSpan {
    Id stem{};
    WallSide side{WallSide::Left};
    double low{}, high{};
};

struct WallPlan {
    double elevation{}, height{};
    std::map<Id, WallAxis> axes;
    std::map<Id, WallQuad> quads;
    std::map<Id, std::vector<WallTeeSpan>> incomingTees;
};

struct WallProjection {
    Body body;
    WallTopologyRoles roles;
    std::map<Id, std::vector<Id>> vertexDescendants, edgeDescendants, faceDescendants;
};

// Checks graph incidence, wall contact and opening clearance. Throws on invalid input.
WallPlan solveWallGraph(const WallGraph &graph);

// Build one root geometry body from a solved graph. Previous roles and geometry are
// supplied together to maintain native identity, allocator floors and appearance.
WallProjection projectWall(const WallGraph &graph, const WallPlan &plan, Id wall,
                           const Body *previous = nullptr,
                           const WallTopologyRoles *previousRoles = nullptr);
} // namespace sketchy
