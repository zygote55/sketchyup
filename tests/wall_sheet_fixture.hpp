#pragma once
#include "core/wall_commands.hpp"

namespace sketchy::test {
struct TwoRoomWallFixture {
    Id south{}, east{}, north{}, west{}, divider{};
};

inline TwoRoomWallFixture createTwoRoomWallFixture(Document &doc) {
    const auto south = createWall(doc, WallPointNode{0, 0}, WallPointNode{10, 0}, .2);
    const auto first = doc.wallGraph()->walls.at(south);
    const auto east = createWall(doc, first.end, WallPointNode{10, 6}, .2);
    const auto north = createWall(doc, doc.wallGraph()->walls.at(east).end, WallPointNode{0, 6}, .2);
    const auto west = createWall(doc, doc.wallGraph()->walls.at(north).end, first.start, .2);
    const auto divider = createWall(doc, WallTeeNode{south, 4}, WallTeeNode{north, 6}, .2);
    return {south, east, north, west, divider};
}
} // namespace sketchy::test
