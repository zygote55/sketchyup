#include "core/wall_projection.hpp"
#include "geometry/solid.hpp"
#include <algorithm>
#include <iostream>
#include <limits>
#include <string_view>

namespace {
using namespace sketchy;

void check(bool condition, std::string_view message) {
    if (!condition)
        throw std::runtime_error(std::string(message));
}

void near(double actual, double expected, std::string_view message) {
    check(std::abs(actual - expected) < 1e-8, message);
}

void volume(const WallProjection &projection, double expected) {
    const auto &body = projection.body;
    const auto shells = analyzeSolidShells(body.surface, body.topology);
    check(shells.shells.size() == 1 && shells.report.volume &&
              shells.shells.front().signedVolume > 0,
          "Wall has one outward native shell");
    near(*shells.report.volume, expected, "Wall volume follows the trim and cuts");
}

void reject(const WallGraph &graph, std::string_view code) {
    try {
        (void)solveWallGraph(graph);
    } catch (const std::runtime_error &error) {
        check(error.what() == code, "Expected " + std::string(code) + ", got " + error.what());
        return;
    }
    throw std::runtime_error("Expected rejection " + std::string(code));
}

WallGraph straightWall(double end = 12) {
    WallGraph graph;
    graph.height = 3;
    graph.nextNodeId = 3;
    graph.nodes = {{1, WallPointNode{0, 0}}, {2, WallPointNode{end, 0}}};
    graph.walls = {{1, Wall{1, 2, .2, WallJustification::Center, {}}}};
    return graph;
}

WallGraph angledTee() {
    auto graph = straightWall(4);
    graph.nextNodeId = 5;
    graph.nodes.emplace(3, WallTeeNode{1, 2});
    graph.nodes.emplace(4, WallPointNode{3.8, 2.4});
    graph.walls.at(1).justification = WallJustification::Left;
    graph.walls.emplace(2, Wall{3, 4, .2, WallJustification::Left, {}});
    return graph;
}

void joins() {
    auto corner = straightWall(4);
    corner.nextNodeId = 4;
    corner.nodes.emplace(3, WallPointNode{1.8, 2.4});
    corner.walls.at(1).thickness = .4;
    corner.walls.emplace(2, Wall{1, 3, .2, WallJustification::Left, {}});
    const auto miter = solveWallGraph(corner);
    near(length(miter.quads.at(1)[0] - Vec3{-.4, -.2, 0}), 0, "Angled outer seam");
    near(length(miter.quads.at(1)[3] - Vec3{.15, .2, 0}), 0, "Angled inner seam");
    near(length(miter.quads.at(1)[0] - miter.quads.at(2)[3]), 0, "Common miter cap");
    volume(projectWall(corner, miter, 1), 4.95);
    volume(projectWall(corner, miter, 2), 1.845);
    corner.nodes.at(3) = WallPointNode{-2, 0};
    reject(corner, "JOIN_ANGLE");
    corner.nodes.at(3) = WallPointNode{.03, .04};
    reject(corner, "JOIN_COLLAPSE");

    auto chain = angledTee();
    chain.elevation = -2;
    const auto tee = solveWallGraph(chain);
    near(length(tee.quads.at(2)[0] - Vec3{2.15, .2, -2}), 0, "Angled tee cap");
    near(tee.incomingTees.at(1).front().low, 1.9, "Carrier-side tee interval start");
    near(tee.incomingTees.at(1).front().high, 2.15, "Carrier-side tee interval end");
    volume(projectWall(chain, tee, 1), 2.4);
    volume(projectWall(chain, tee, 2), 1.695);

    chain.nodes.emplace(5, WallTeeNode{2, 1.5});
    chain.nodes.emplace(6, WallPointNode{1.3, 2.4});
    chain.walls.emplace(3, chain.walls.at(1));
    chain.walls.at(1) = {5, 6, .2, WallJustification::Center, {}};
    std::get<WallTeeNode>(chain.nodes.at(3)).carrier = 3;
    chain.nextNodeId = 7;
    const auto nested = solveWallGraph(chain);
    near(length(nested.axes.at(1).start - Vec3{2.9, 1.2, -2}), 0, "Nested tee station");
    volume(projectWall(chain, nested, 1), 1.08);
    chain.nodes.at(1) = WallTeeNode{1, 1};
    reject(chain, "TEE_CYCLE");
}

WallOpening door(double station) {
    return {1, WallSide::Right, WallOpeningKind::Door, station, 0, 1, 2.1};
}

WallOpening window(double station, double sill = .65) {
    return {1, WallSide::Left, WallOpeningKind::Window, station, sill, 1, .65};
}

void mixedOpenings() {
    auto graph = straightWall();
    auto base = projectWall(graph, solveWallGraph(graph), 1);
    const Id baseFloor = base.roles.faces.at("floor");
    const Id baseEdge = base.roles.edges.at("floor/right");
    const std::array<float, 3> floorColor{.1f, .2f, .3f};
    base.body.surface.nextId = 1000;
    base.body.topology.nextId = 2000;
    base.body.faceColors[baseFloor] = floorColor;
    base.body.edgeAppearances[baseEdge] = {true, false, false};
    base.body.name = "Divider";

    graph.openings = {{81, door(2)}, {82, window(5)}, {83, window(5, 1.7)}, {84, door(9)}};
    auto cut = projectWall(graph, solveWallGraph(graph), 1, &base.body, &base.roles);
    volume(cut, .2 * (36 - 2 * 2.1 - 2 * .65));
    check(cut.body.name == "Divider" && cut.roles.faces.at("floor") == baseFloor &&
              cut.roles.edges.at("floor/right") == baseEdge,
          "Base identity and appearance survive");
    const Id floor81 = cut.roles.faces.at("floor/door/81");
    const Id edge81 = cut.roles.edges.at("floor/door/81/right");
    const Id floor84 = cut.roles.faces.at("floor/door/84");
    const Id edge84 = cut.roles.edges.at("floor/door/84/right");
    const Id head81 = cut.roles.faces.at("door/81/head");
    const Id head82 = cut.roles.faces.at("window/82/head");
    const Id corner84 = cut.roles.vertices.at("door/84/left/low-top");
    check(floor81 >= 1000 && edge81 >= 2000 && head82 >= 1000 && corner84 >= 1000,
          "Split geometry allocates above saved native floors");
    check(cut.faceDescendants.at(baseFloor) == std::vector<Id>{baseFloor, floor81, floor84} &&
              cut.edgeDescendants.at(baseEdge) == std::vector<Id>{baseEdge, edge81, edge84} &&
              cut.body.faceColors.at(floor81) == floorColor &&
              cut.body.edgeAppearances.at(edge84).hidden,
          "Floor split has explicit styled lineage");
    cut.body.faceMaterials[head81] = {7, 8};

    std::swap(graph.openings.at(81).station, graph.openings.at(84).station);
    graph.openings.at(81).width = 1.4;
    graph.nodes.at(2) = WallPointNode{11, 0};
    const auto reordered = projectWall(graph, solveWallGraph(graph), 1, &cut.body, &cut.roles);
    volume(reordered, .2 * (33 - 2.4 * 2.1 - 2 * .65));
    check(reordered.roles == cut.roles &&
              reordered.body.surface.nextId == cut.body.surface.nextId &&
              reordered.body.topology.nextId == cut.body.topology.nextId &&
              reordered.body.faceMaterials.at(head81) == MaterialSides{7, 8} &&
              reordered.vertexDescendants.at(corner84) == std::vector<Id>{corner84},
          "Opening reorder, resize and wall trim retain semantic IDs and floors");
    near(reordered.body.surface.vertices.at(corner84).x, 1.5,
         "Surviving door corner follows its cut");

    graph.openings.erase(81);
    graph.openings.erase(82);
    auto removed = projectWall(graph, solveWallGraph(graph), 1, &reordered.body, &reordered.roles);
    volume(removed, .2 * (33 - 2.1 - .65));
    check(removed.faceDescendants.at(floor81) == std::vector<Id>{floor84} &&
              removed.edgeDescendants.at(edge81) == std::vector<Id>{edge84} &&
              removed.faceDescendants.at(head81).empty() &&
              removed.faceDescendants.at(head82).empty() &&
              !removed.body.faceMaterials.contains(head81) &&
              removed.body.edgeAppearances.at(edge84).hidden,
          "Removal merges floor spans and retires reveal roles and their appearance");
    graph.openings.emplace(81, door(9));
    const auto restored =
        projectWall(graph, solveWallGraph(graph), 1, &removed.body, &removed.roles);
    check(restored.roles.faces.at("door/81/head") >= reordered.body.surface.nextId &&
              restored.roles.edges.at("floor/door/81/right") >= reordered.body.topology.nextId,
          "Reinsertion never reuses retired entity IDs");
    const auto reprojection =
        projectWall(graph, solveWallGraph(graph), 1, &restored.body, &restored.roles);
    check(reprojection.body == restored.body && reprojection.roles == restored.roles,
          "Stored body and role correspondence rematerializes exactly");
}

void refusals() {
    auto graph = straightWall();
    graph.openings = {{30, door(2)}, {31, window(3)}};
    reject(graph, "OPENING_OVERLAP");
    graph.openings.at(31).station -= .1;
    reject(graph, "OPENING_OVERLAP");
    graph.openings.at(31).station = .5;
    reject(graph, "OPENING_END_CLEARANCE");
    graph.openings.at(31).station = 5;
    graph.openings.at(31).sill = 0;
    reject(graph, "OPENING_HEIGHT");
    graph.openings.at(31).sill = 2.36;
    reject(graph, "OPENING_HEIGHT");
    graph.openings.at(31).width = std::numeric_limits<double>::infinity();
    reject(graph, "OPENING_SIZE");

    auto tee = angledTee();
    tee.openings = {{30, window(2.6)}};
    reject(tee, "OPENING_TEE_CLEARANCE");
    tee.openings.at(30).station = 3;
    (void)solveWallGraph(tee);
    tee.openings.clear();
    std::get<WallTeeNode>(tee.nodes.at(3)).station = 0;
    reject(tee, "TEE_STATION");

    graph = straightWall();
    graph.nextNodeId = 5;
    graph.nodes.emplace(3, WallPointNode{3, .2 + 2 * tolerance});
    graph.nodes.emplace(4, WallPointNode{7, .2 + 2 * tolerance});
    graph.walls.emplace(2, Wall{3, 4, .2, WallJustification::Center, {}});
    reject(graph, "WALL_INTERSECTION");
    graph.nodes.at(3) = WallPointNode{3, .2 + 8 * tolerance};
    graph.nodes.at(4) = WallPointNode{7, .2 + 8 * tolerance};
    (void)solveWallGraph(graph);
    for (Id id = 3; id <= maxWallGraphWalls + 1; ++id)
        graph.walls.emplace(id, graph.walls.at(2));
    reject(graph, "WALL_BUDGET");

    graph = straightWall();
    for (Id id = 3; id <= maxWallGraphNodes + 1; ++id)
        graph.nodes.emplace(id, WallPointNode{});
    reject(graph, "NODE_BUDGET");

    graph = straightWall();
    for (Id id = 2; id <= maxWallGraphOpenings + 2; ++id)
        graph.openings.emplace(id, window(5));
    reject(graph, "OPENING_BUDGET");
}
} // namespace

int main() {
    try {
        joins();
        mixedOpenings();
        refusals();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
