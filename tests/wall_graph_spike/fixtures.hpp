#pragma once

#include "geometry/surface.hpp"
#include <array>
#include <map>
#include <variant>

namespace spike {
using namespace sketchy;

struct Tee {
    Id carrier;
    double station;
};
using Node = std::variant<Vec3, Tee>;

enum class Justification { Center, Left, Right };
struct Wall {
    Id start{}, end{};
    double thickness{};
    Justification justification{Justification::Center};
};
struct Graph {
    std::map<Id, Node> nodes;
    std::map<Id, Wall> walls;
    double elevation{};
    double height{3};
    Id nextNodeId{1};
};

inline Graph angledCorner() {
    return {{{1, Vec3{0, 0, 0}}, {2, Vec3{4, 0, 0}}, {3, Vec3{1.8, 2.4, 0}}},
            {{1, {1, 2, .4}}, {2, {1, 3, .2, Justification::Left}}}, 0, 3, 4};
}

inline Graph angledTee() {
    return {{{1, Vec3{0, 0, 0}}, {2, Vec3{4, 0, 0}},
             {3, Tee{1, 2}}, {4, Vec3{3.8, 2.4, 0}}},
            {{1, {1, 2, .2, Justification::Left}}, {2, {3, 4, .2, Justification::Left}}},
            0, 3, 5};
}

inline Graph twoRooms() {
    return {{{1, Vec3{0, 0, 0}}, {2, Vec3{10, 0, 0}}, {3, Vec3{10, 6, 0}},
             {4, Vec3{0, 6, 0}}, {5, Tee{1, 4}}, {6, Tee{3, 6}}},
            {{1, {1, 2, .2}}, {2, {2, 3, .2}}, {3, {3, 4, .2}},
             {4, {4, 1, .2}}, {5, {5, 6, .2}}},
            0, 3, 7};
}
} // namespace spike
