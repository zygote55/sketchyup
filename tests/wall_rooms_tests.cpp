#include "core/wall_commands.hpp"
#include "core/wall_projection.hpp"
#include "core/wall_rooms.hpp"
#include "io/document_io.hpp"
#include "wall_opening_fixture.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace sketchy;
namespace {
using Diagnostic = WallRoomDiagnosticKind;
using Relationship = WallRoomRelationshipKind;

void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

void area(const WallRoom &room, double expected) {
    check(std::abs(room.signedNetArea - expected) < tolerance, "Unexpected finished room area");
    check(std::ranges::all_of(room.footprint, [](Vec3 point) { return point.z == 0; }),
          "Footprint must be in XY");
}

bool diagnostic(const WallRoomPlan &plan, Diagnostic kind, Id node = 0) {
    return std::ranges::any_of(plan.diagnostics, [&](const auto &entry) {
        return entry.kind == kind && (!node || std::ranges::find(entry.nodes, node) != entry.nodes.end());
    });
}

const WallRoom &roomOn(const WallRoomPlan &plan, Id wall, WallSide side) {
    for (const auto &room : plan.rooms)
        if (std::ranges::any_of(room.boundary, [&](const auto &span) {
                return span.wall == wall && span.side == side;
            }))
            return room;
    throw std::runtime_error("Room missing finished wall side");
}

struct Perimeter {
    Id south{}, east{}, north{}, west{};
};

Perimeter rectangle(Document &doc, double x = 0, double level = 0) {
    const auto south = createWall(doc, WallPointNode{x, 0}, WallPointNode{x + 10, 0}, .2,
                                  WallJustification::Center, 3, level);
    const auto first = doc.wallGraph()->walls.at(south);
    const auto east = createWall(doc, first.end, WallPointNode{x + 10, 6}, .2);
    const auto north = createWall(doc, doc.wallGraph()->walls.at(east).end, WallPointNode{x, 6}, .2);
    const auto west = createWall(doc, doc.wallGraph()->walls.at(north).end, first.start, .2);
    return {south, east, north, west};
}

void splitMoveMergeAndReload() {
    Document doc;
    const auto [south, east, north, west] = rectangle(doc, 0, 2.5);
    const auto single = deriveWallRooms(doc);
    check(single.rooms.size() == 1 && single.diagnostics.empty(), "Expected one closed room");
    area(single.rooms.front(), 56.84);
    check(single.rooms.front().name == "Room 1" && single.rooms.front().level == 2.5,
          "Room name or level missing");

    const auto divider = createWall(doc, WallTeeNode{south, 4}, WallTeeNode{north, 6}, .2);
    const auto tee = doc.wallGraph()->walls.at(divider).start;
    const auto split = deriveWallRooms(doc);
    check(split.rooms.size() == 2 && split.diagnostics.empty(), "Expected two closed rooms");
    const auto &left = roomOn(split, divider, WallSide::Left);
    const auto &right = roomOn(split, divider, WallSide::Right);
    area(left, 22.04);
    area(right, 33.64);
    check(left.boundary.size() == 4 && right.boundary.size() == 4, "Wrong room boundary membership");
    const auto southSpan = std::ranges::find(left.boundary, south, &WallRoomSpan::wall);
    check(southSpan != left.boundary.end() && southSpan->toNode == tee &&
              length(southSpan->to - Vec3{3.9, .1, 0}) < tolerance,
          "Carrier must end at its actual stem contact corner");
    const auto change = compareWallRooms(single, split);
    check(change.retained.empty() && change.affected.size() == 1 &&
              change.affected.front().kind == Relationship::Split &&
              change.affected.front().before == std::vector{single.rooms.front().id} &&
              change.affected.front().after == std::vector{split.rooms[0].id, split.rooms[1].id},
          "Split must report both new identities");
    const auto undoSplit = compareWallRooms(split, single);
    check(undoSplit.retained.empty() && undoSplit.affected.size() == 1 &&
              undoSplit.affected.front().kind == Relationship::Merged,
          "Merge must report both original identities");
    doc.undo();
    check(deriveWallRooms(doc) == single, "Undo did not restore the original room");
    doc.redo();
    check(deriveWallRooms(doc) == split, "Redo did not restore the room split");

    const auto [door, window, sibling] = test::createWallOpeningFixture(doc);
    setWallOpening(doc, door, {divider, WallSide::Right, WallOpeningKind::Door, 1.5, 0, .9, 2.1});
    setWallOpening(doc, window, {divider, WallSide::Left, WallOpeningKind::Window, 4, .8, 1, 1.2});
    check(deriveWallRooms(doc) == split, "Openings changed the continuous room boundary");

    slideWall(doc, divider, -1);
    const auto moved = deriveWallRooms(doc);
    check(moved.rooms.size() == 2 && moved.diagnostics.empty(), "Slide broke a room boundary");
    area(roomOn(moved, divider, WallSide::Left), 27.84);
    area(roomOn(moved, divider, WallSide::Right), 27.84);
    const auto slide = compareWallRooms(split, moved);
    check(slide.affected.empty() && slide.retained == std::vector{split.rooms[0].id, split.rooms[1].id},
          "Sliding the divider changed room identities");
    check(deriveWallRooms(decodeContainer(encodeContainer(doc))) == moved,
          "Native reopening changed room footprints or identities");
    doc.undo();
    check(deriveWallRooms(doc) == split, "Undo did not restore areas and identities");
}

void angledReversedContacts() {
    Document doc;
    const auto south = createWall(doc, WallPointNode{0, 0}, WallPointNode{10, 0}, .2);
    const auto first = doc.wallGraph()->walls.at(south);
    const auto east = createWall(doc, first.end, WallPointNode{9, 6}, .4, WallJustification::Left);
    const auto north = createWall(doc, doc.wallGraph()->walls.at(east).end,
                                  WallPointNode{0, 6}, .3, WallJustification::Left);
    createWall(doc, doc.wallGraph()->walls.at(north).end, first.start, .2, WallJustification::Right);
    const auto divider = createWall(doc, WallTeeNode{south, 4}, WallTeeNode{north, 4}, .4);
    const auto plan = deriveWallRooms(doc);
    check(plan.rooms.size() == 2 && plan.diagnostics.empty(), "Angled plan did not close");
    const double slopeScale = std::sqrt(37.) / 6.;
    const double meanY = 2.9;
    const double leftX = 4 + meanY / 6 - .2 * slopeScale;
    const double rightX = 4 + meanY / 6 + .2 * slopeScale;
    const double eastX = 10 - meanY / 6 - .4 * slopeScale;
    area(roomOn(plan, divider, WallSide::Left), 5.6 * leftX);
    area(roomOn(plan, divider, WallSide::Right), 5.6 * (eastX - rightX));

    auto reversed = *doc.wallGraph();
    const auto solved = solveWallGraph(reversed);
    for (auto &[id, wall] : reversed.walls) {
        std::swap(wall.start, wall.end);
        if (wall.justification == WallJustification::Left)
            wall.justification = WallJustification::Right;
        else if (wall.justification == WallJustification::Right)
            wall.justification = WallJustification::Left;
    }
    for (auto &[id, node] : reversed.nodes)
        if (auto *tee = std::get_if<WallTeeNode>(&node))
            tee->station = solved.axes.at(tee->carrier).length - tee->station;

    const auto remapped = deriveWallRooms(reversed);
    check(remapped.rooms.size() == 2 && remapped.diagnostics.empty(), "Remapped plan did not close");
    for (size_t i = 0; i < plan.rooms.size(); ++i) {
        const auto &old = plan.rooms[i];
        const auto &room = remapped.rooms[i];
        area(room, old.signedNetArea);
        check(room.id == old.id && room.footprint.size() == old.footprint.size() &&
                  room.boundary.size() == old.boundary.size(), "Reversal changed room topology");
        for (size_t j = 0; j < room.footprint.size(); ++j) {
            const auto &span = room.boundary[j];
            const auto &original = old.boundary[j];
            check(length(room.footprint[j] - old.footprint[j]) < tolerance &&
                      span.wall == original.wall && span.side != original.side &&
                      span.fromNode == original.fromNode && span.toNode == original.toNode,
                  "Axis reversal failed to remap the directed side");
        }
    }
}

void gapsBranchesAndIslands() {
    Document doc;
    const auto [south, east, north, west] = rectangle(doc);
    const auto base = deriveWallRooms(doc);
    const auto divider = createWall(doc, WallTeeNode{south, 4}, WallTeeNode{north, 6}, .2);
    const auto split = deriveWallRooms(doc);
    detachWallEnd(doc, divider, false, {4, 5.5});
    const auto gap = deriveWallRooms(doc);
    const auto tip = doc.wallGraph()->walls.at(divider).end;
    check(gap.rooms.size() == 1 && diagnostic(gap, Diagnostic::OpenBoundary, tip),
          "A gap at the divider must merge the rooms and identify the free end");
    area(gap.rooms.front(), 56.84 - .2 * (5.5 - .1));
    check(gap.rooms.front().footprint.size() == 8 && gap.rooms.front().boundary.size() == 7,
          "Branch cap is missing from the footprint");
    check(gap.rooms.front().id != base.rooms.front().id &&
              gap.rooms.front().id != split.rooms[0].id && gap.rooms.front().id != split.rooms[1].id,
          "Merged room inherited an unrelated identity");
    const auto merge = compareWallRooms(split, gap);
    check(merge.retained.empty() && merge.affected.size() == 1 &&
              merge.affected.front().kind == Relationship::Merged,
          "Merged room must relate to both old rooms");
    doc.undo();
    check(deriveWallRooms(doc) == split, "Undo did not close the divider gap");
    doc.undo();

    rectangle(doc, 15);
    const auto two = deriveWallRooms(doc);
    check(two.rooms.size() == 2 && two.diagnostics.empty() &&
              compareWallRooms(base, two).retained == std::vector{base.rooms.front().id},
          "Disconnected complete plans must derive independently");
    const auto island = createWall(doc, WallPointNode{2, 2}, WallPointNode{5, 2}, .2);
    const auto holed = deriveWallRooms(doc);
    check(holed.rooms.size() == 1 && diagnostic(holed, Diagnostic::UnsupportedHole) &&
              diagnostic(holed, Diagnostic::OpenBoundary, doc.wallGraph()->walls.at(island).start),
          "An interior island must report a hole without suppressing other rooms");
    doc.undo();

    auto overlap = *doc.wallGraph();
    const auto northStart = overlap.walls.at(north).start;
    std::get<WallPointNode>(overlap.nodes.at(northStart)).x = 17;
    const auto invalid = deriveWallRooms(overlap);
    check(invalid.rooms.empty() && diagnostic(invalid, Diagnostic::InvalidGraph),
          "Overlapping authored walls must fail explicitly");

    detachWallEnd(doc, west, true, {0, 5.6});
    const auto broken = deriveWallRooms(doc);
    check(broken.rooms.size() == 1 && diagnostic(broken, Diagnostic::OpenBoundary) &&
              broken.rooms.front().id == holed.rooms.front().id,
          "A perimeter gap must remove only the room on that component");
}

void interiorSplit() {
    Document doc;
    const auto outer = rectangle(doc);
    const auto original = deriveWallRooms(doc);
    const auto south = createWall(doc, WallPointNode{4, 2}, WallPointNode{7, 2}, .2);
    const auto first = doc.wallGraph()->walls.at(south);
    const auto east = createWall(doc, first.end, WallPointNode{7, 4}, .2);
    const auto north = createWall(doc, doc.wallGraph()->walls.at(east).end, WallPointNode{4, 4}, .2);
    createWall(doc, doc.wallGraph()->walls.at(north).end, first.start, .2);
    createWall(doc, WallTeeNode{outer.south, 5}, WallTeeNode{south, 1}, .2);

    const auto split = deriveWallRooms(doc);
    check(split.rooms.size() == 2 && split.diagnostics.empty(),
          "A joined interior perimeter must produce two simple room footprints");
    area(roomOn(split, south, WallSide::Left), 5.04);
    area(roomOn(split, south, WallSide::Right), 49.44);
    const auto changes = compareWallRooms(original, split);
    check(changes.retained.empty() && changes.affected.size() == 1 &&
              changes.affected.front().kind == Relationship::Split &&
              changes.affected.front().after.size() == 2,
          "An interior split must include the room that shares no old wall sides");
}

void simultaneousChanges() {
    Document doc;
    const auto walls = rectangle(doc);
    const auto divider = createWall(doc, WallTeeNode{walls.south, 4}, WallTeeNode{walls.north, 6}, .2);
    const auto before = deriveWallRooms(doc);
    slideWall(doc, divider, 1.5);
    createWall(doc, WallTeeNode{walls.south, 7}, WallTeeNode{walls.north, 3}, .2);
    createWall(doc, WallTeeNode{walls.west, 3}, WallTeeNode{divider, 3}, .2);
    const auto after = deriveWallRooms(doc);
    const auto changes = compareWallRooms(before, after);
    check(after.rooms.size() == 4 && changes.affected.size() == 2 &&
              std::ranges::all_of(changes.affected, [](const auto &item) {
                  return item.kind == Relationship::Split && item.before.size() == 1 &&
                         item.after.size() == 2;
              }), "Sliding the divider must not cross-link independent splits");
    const auto reverse = compareWallRooms(after, before);
    check(reverse.affected.size() == 2 && std::ranges::all_of(reverse.affected, [](const auto &item) {
              return item.kind == Relationship::Merged;
          }), "Independent merges were cross-linked");

    WallRoomPlan square, diamond;
    auto &a = square.rooms.emplace_back();
    a.id = "square";
    a.footprint = {{0, 0, 0}, {10, 0, 0}, {10, 10, 0}, {0, 10, 0}};
    auto &b = diamond.rooms.emplace_back();
    b.id = "diamond";
    b.footprint = {{5, 0, 0}, {10, 5, 0}, {5, 10, 0}, {0, 5, 0}};
    const auto inscribed = compareWallRooms(square, diamond);
    check(inscribed.affected.size() == 1 && inscribed.affected.front().kind == Relationship::Changed,
          "An inscribed room has positive interior overlap");
}

void ordinaryGeometry() {
    Document doc;
    doc.addFace({{{0, 0, 0}, {10, 0, 0}, {10, 6, 0}, {0, 6, 0}}}, "Ordinary rectangle");
    const auto rooms = deriveWallRooms(doc);
    check(rooms.rooms.empty() && rooms.diagnostics.empty(), "Ordinary geometry produced a room");
}
} // namespace

int main() {
    try {
        splitMoveMergeAndReload();
        angledReversedContacts();
        gapsBranchesAndIslands();
        interiorSplit();
        simultaneousChanges();
        ordinaryGeometry();
        std::cout << "Wall room areas, identities, diagnostics and native round-trip passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
