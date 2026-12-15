#include "core/groups.hpp"
#include "core/wall_commands.hpp"
#include "core/wall_rules.hpp"
#include "io/document_io.hpp"
#include "wall_opening_fixture.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <string_view>

using namespace sketchy;

namespace {
void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

void near(double actual, double expected) {
    check(std::abs(actual - expected) <= tolerance, "Unexpected opening station or clear gap");
}

template <class Operation>
void rejects(Document &doc, std::string_view code, Operation operation) {
    const auto before = doc.readSnapshot();
    const auto history = doc.history();
    try {
        operation();
    } catch (const std::runtime_error &error) {
        if (!std::string_view(error.what()).starts_with(code))
            throw;
        check(doc.wallGraph() == before.wallGraph() && doc.bodies() == before.bodies() &&
                  doc.instances() == before.instances() && doc.definitions() == before.definitions() &&
                  doc.revision() == before.revision() && doc.nextId() == before.nextId() &&
                  doc.nextWallNodeId() == before.nextWallNodeId() &&
                  doc.history().total == history.total && doc.history().position == history.position &&
                  doc.history().bytes == history.bytes,
              "Rejected rule operation changed the document or history");
        return;
    }
    throw std::runtime_error("Expected refusal with " + std::string(code));
}

struct Fixture {
    Document doc;
    Id wall = createWall(doc, WallPointNode{0, 0}, WallPointNode{12, 0}, .2);
    Id other = createWall(doc, WallPointNode{0, 5}, WallPointNode{12, 5}, .2);
    Id end = doc.wallGraph()->walls.at(wall).end;
    test::WallOpeningFixture placements = test::createWallOpeningFixture(doc);

    Fixture() {
        const auto [door, window, sibling] = placements;
        setWallOpening(doc, door, {wall, WallSide::Right, WallOpeningKind::Door, 2, 0, .9, 2.1});
        setWallOpening(doc, window, {wall, WallSide::Left, WallOpeningKind::Window, 6, .8, 1, 1.2});
        setWallOpening(doc, sibling, {wall, WallSide::Left, WallOpeningKind::Door, 9.5, 0, .9, 2.1});
    }

    WallOpening opening(Id placement) const {
        return doc.wallGraph()->openings.at(placement);
    }

    WallFixedOffset fixed(WallRuleAnchor anchor, double offset, Id driver = 0) const {
        return {wall, anchor, driver, offset};
    }
};

void fixedDependenciesAndRelease() {
    Fixture f;
    auto &doc = f.doc;
    const auto [door, window, sibling] = f.placements;
    const auto originalRevision = doc.revision();
    editWallRules(doc, {{window, f.fixed(WallRuleAnchor::Opening, 4, door)},
                        {sibling, f.fixed(WallRuleAnchor::Opening, 3.5, window)}});
    check(doc.revision() == originalRevision + 1, "Installing two rules uses one edit");
    auto driver = f.opening(door);
    driver.station = 2.5;
    const auto changed = setWallOpening(doc, door, driver);
    check(changed.contains(f.wall) && changed.contains(window) && changed.contains(sibling),
          "Change report includes the resulting wall projection and dependent placements");
    near(f.opening(window).station, 6.5);
    near(f.opening(sibling).station, 10);

    auto manual = f.opening(window);
    manual.station = 6.25;
    rejects(doc, "WALL_RULE_DRIVEN", [&] { setWallOpening(doc, window, manual); });
    rejects(doc, "WALL_RULE_RELEASE", [&] { detachWallOpening(doc, door); });
    rejects(doc, "WALL_RULE_RELEASE", [&] { deleteWallOpening(doc, window); });
    rejects(doc, "WALL_RULE_CYCLE", [&] {
        setWallRule(doc, door, f.fixed(WallRuleAnchor::Opening, -7.5, sibling));
    });
    rejects(doc, "WALL_RULE_REFERENCE", [&] {
        setWallRule(doc, door, f.fixed(WallRuleAnchor::Opening, 1, doc.nextId()));
    });
    rejects(doc, "WALL_RULE_DRIVER", [&] {
        setWallRule(doc, door, f.fixed(WallRuleAnchor::Start, std::numeric_limits<double>::infinity()));
    });
    rejects(doc, "WALL_RULE_HOST", [&] {
        setWallRule(doc, door, WallFixedOffset{f.other, WallRuleAnchor::Start, 0, 2.5});
    });

    setEntityState(doc, f.wall, {}, true);
    rejects(doc, "WALL_RULE_LOCKED", [&] {
        setWallRule(doc, door, f.fixed(WallRuleAnchor::Start, 2.5));
    });
    rejects(doc, "WALL_RULE_LOCKED", [&] {
        auto candidate = *doc.wallGraph();
        candidate.rules.emplace(door, f.fixed(WallRuleAnchor::Start, 2.5));
        Edit edit{"Install rule on a locked wall", {}};
        edit.wallGraph.emplace(doc.wallGraph(), std::move(candidate));
        doc.apply(std::move(edit), doc.revision());
    });
    setEntityState(doc, f.wall, {}, false);
    setEntityState(doc, sibling, {}, true);
    rejects(doc, "WALL_RULE_LOCKED", [&] { releaseWallRule(doc, sibling); });
    driver.station = 2.75;
    rejects(doc, "Cannot edit a locked", [&] { setWallOpening(doc, door, driver); });
    setEntityState(doc, sibling, {}, false);

    setWallRule(doc, door, f.fixed(WallRuleAnchor::Start, 2));
    near(f.opening(sibling).station, 9.5);
    setWallRule(doc, door, f.fixed(WallRuleAnchor::End, -10));
    const auto beforeMove = doc.readSnapshot();
    moveWallNode(doc, f.end, WallPointNode{13, 0});
    near(f.opening(door).station, 3);
    near(f.opening(window).station, 7);
    near(f.opening(sibling).station, 10.5);
    check(doc.bodies().at(f.other) == beforeMove.bodies().at(f.other),
          "Host edits preserve the unaffected wall");
    const auto movedGraph = doc.wallGraph();
    doc.undo();
    check(doc.wallGraph() == beforeMove.wallGraph() && doc.bodies() == beforeMove.bodies(),
          "One undo restores the host, stations and placements");
    doc.redo();
    check(doc.wallGraph() == movedGraph, "One redo restores the solved stations");
    rejects(doc, "WALL_RULE_CLEARANCE", [&] { moveWallNode(doc, f.end, WallPointNode{10.2, 0}); });

    const auto frozen = doc.wallGraph()->openings;
    const auto bodies = doc.bodies();
    editWallRules(doc, {{door, std::nullopt}, {window, std::nullopt}, {sibling, std::nullopt}});
    check(doc.wallGraph()->rules.empty() && doc.wallGraph()->openings == frozen &&
              doc.bodies() == bodies, "Release freezes the stations and leaves placements shared");
    detachWallOpening(doc, door);
    deleteWallOpening(doc, window);
    check(doc.instances().contains(door) && !doc.instances().contains(window),
          "Explicit detach and delete work after release");
}

void ownershipAndRoundoff() {
    Fixture f;
    auto &doc = f.doc;
    const auto [door, window, sibling] = f.placements;
    const auto follower = f.fixed(WallRuleAnchor::Opening, 4, door);
    setEntityState(doc, door, {}, true);
    rejects(doc, "WALL_RULE_LOCKED", [&] { setWallRule(doc, window, follower); });
    setEntityState(doc, door, {}, false);
    setWallRule(doc, window, follower);
    setEntityState(doc, door, {}, true);
    rejects(doc, "WALL_RULE_LOCKED", [&] { releaseWallRule(doc, window); });
    setEntityState(doc, door, {}, false);
    releaseWallRule(doc, window);

    const WallEqualSpacing pair{f.wall, {door, window}, 0, 0};
    const auto fixed = f.fixed(WallRuleAnchor::Start, 2);
    setWallRule(doc, door, fixed);
    rejects(doc, "WALL_RULE_CONFLICT", [&] { setWallRule(doc, door, pair); });
    releaseWallRule(doc, door);
    WallEqualSpacing triple{f.wall, {door, window, sibling}, 0, 0};
    triple.members.reserve(64);
    auto graph = *doc.wallGraph();
    graph.rules.emplace(door, std::move(triple));
    solveWallRules(graph);
    setWallRule(doc, door, graph.rules.at(door));
    rejects(doc, "WALL_RULE_CONFLICT", [&] { setWallRule(doc, door, fixed); });
    rejects(doc, "WALL_RULE_CONFLICT", [&] { setWallRule(doc, door, pair); });
    releaseWallRule(doc, door);

    // Install a valid rule whose computed value differs by less than the file tolerance.
    auto drifted = *doc.wallGraph();
    drifted.rules.emplace(door, f.fixed(WallRuleAnchor::Start, f.opening(door).station + tolerance / 4));
    Edit edit{"Load roundoff", {}};
    edit.wallGraph.emplace(doc.wallGraph(), drifted);
    doc.apply(std::move(edit), doc.revision());
    setEntityState(doc, f.wall, {}, true);
    const auto host = doc.bodies().at(f.wall);
    moveWallNode(doc, doc.wallGraph()->walls.at(f.other).end, WallPointNode{13, 5});
    check(doc.bodies().at(f.wall) == host && doc.wallGraph()->openings == drifted.openings,
          "Unchanged rules preserve a locked host with load-admitted station roundoff");
    setEntityState(doc, f.wall, {}, false);
    detachWallOpening(doc, window);
    rejects(doc, "OPENING_END_CLEARANCE", [&] {
        setWallOpening(doc, window, {f.other, WallSide::Left, WallOpeningKind::Window, .1, .8, 1, 1.2});
    });
}

void spacingWidthsAndPersistedValidation() {
    Fixture f;
    auto &doc = f.doc;
    const auto [door, window, sibling] = f.placements;
    const WallEqualSpacing spacing{f.wall, {door, window}, .5, 1};
    setWallRule(doc, window, f.fixed(WallRuleAnchor::Opening, 4, door));
    rejects(doc, "WALL_RULE_CONFLICT", [&] { setWallRule(doc, door, spacing); });
    rejects(doc, "WALL_RULE_MEMBERS", [&] { setWallRule(doc, window, spacing); });
    // The combined candidate frees the existing target and reassigns it even
    // when the replacement's lower key precedes the release in map order.
    editWallRules(doc, {{door, spacing}, {window, std::nullopt},
                        {sibling, f.fixed(WallRuleAnchor::Opening, 3, window)}});
    check(wallRuleForOpening(*doc.wallGraph(), window) == door,
          "A secondary equal-spacing member resolves to its owning rule");

    const auto equalGaps = [&](double length) {
        const auto first = f.opening(door);
        const auto last = f.opening(window);
        const double gap = first.station - first.width / 2 - spacing.startMargin;
        near(last.station - last.width / 2 - (first.station + first.width / 2), gap);
        near(length - (last.station + last.width / 2) - spacing.endMargin, gap);
        near(f.opening(sibling).station - last.station, 3);
    };
    equalGaps(12);
    moveWallNode(doc, f.end, WallPointNode{14, 0});
    equalGaps(14);
    auto wider = f.opening(window);
    wider.width = 1.4;
    setWallOpening(doc, window, wider);
    equalGaps(14);
    rejects(doc, "WALL_RULE_CLEARANCE", [&] { moveWallNode(doc, f.end, WallPointNode{3, 0}); });

    const auto bytes = encodeContainer(doc);
    const auto reopened = decodeContainer(bytes);
    check(reopened.wallGraph() == doc.wallGraph() && encodeContainer(reopened) == bytes,
          "Native persistence retains rule definitions and solved stations");

    auto contradictory = *doc.wallGraph();
    std::get<WallFixedOffset>(contradictory.rules.at(sibling)).offset += .5;
    rejects(doc, "WALL_RULE_CONFLICT", [&] {
        Edit edit{"Contradictory stored rule", {}};
        edit.wallGraph.emplace(doc.wallGraph(), contradictory);
        doc.apply(std::move(edit), doc.revision());
    });
}

void boundedChain() {
    WallGraph graph;
    const Id wall = 1;
    const Id first = 2;
    const Id last = first + maxWallGraphRules - 1;
    graph.walls.emplace(wall, Wall{});
    for (Id placement = first; placement <= last; ++placement) {
        graph.openings[placement].wall = wall;
        // Lower keys depend on higher keys so solving walks the full chain.
        graph.rules.emplace(placement, WallFixedOffset{wall, WallRuleAnchor::Opening, placement + 1, 1});
    }
    graph.rules.at(last) = WallFixedOffset{wall, WallRuleAnchor::Start, 0, 1};
    solveWallRules(graph);
    near(graph.openings.at(first).station, static_cast<double>(maxWallGraphRules));
    validateWallRules(graph);

    const auto before = graph.openings;
    graph.rules.at(last) = WallFixedOffset{wall, WallRuleAnchor::Opening, first, 1};
    bool rejected = false;
    try {
        solveWallRules(graph);
    } catch (const std::runtime_error &error) {
        if (!std::string_view(error.what()).starts_with("WALL_RULE_CYCLE"))
            throw;
        rejected = true;
    }
    check(rejected && graph.openings == before, "A cycle cannot partially update any stations");
}
} // namespace

int main() {
    try {
        boundedChain();
        fixedDependenciesAndRelease();
        ownershipAndRoundoff();
        spacingWidthsAndPersistedValidation();
        std::cout << "Wall rule solving, atomic editing and persistence passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
