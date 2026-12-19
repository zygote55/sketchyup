#include "core/groups.hpp"
#include "core/materials.hpp"
#include "core/wall_commands.hpp"
#include "core/wall_projection.hpp"
#include "io/document_io.hpp"
#include "io/assembly_source.hpp"
#include "io/component_library.hpp"
#include <QCoreApplication>
#include <QFile>
#include <iostream>
#include <limits>

using namespace sketchy;
namespace {
void check(bool ok, const char *why) {
    if (!ok)
        throw std::runtime_error(why);
}

template <class Operation> void refused(Document &doc, Operation op) {
    const auto snapshot = doc.readSnapshot();
    const auto bytes = encodeContainer(doc);
    const auto history = doc.history();
    const bool redo = doc.canRedo();
    try {
        op();
    } catch (const ValidationOracleMismatch &) {
        throw;
    } catch (const std::exception &) {
        check(doc.bodies() == snapshot.bodies() && doc.wallGraph() == snapshot.wallGraph() &&
                  doc.nextWallNodeId() == snapshot.nextWallNodeId() &&
                  doc.revision() == snapshot.revision() && doc.history().position == history.position &&
                  doc.history().bytes == history.bytes && doc.canRedo() == redo &&
                  encodeContainer(doc) == bytes, "Rejected edit changed document or history");
        return;
    }
    throw std::runtime_error("Invalid wall change was accepted");
}

// Independent oracle for the two known finished loops. It uses coordinates of
// the stored face vertices, never the graph solver or a wall centreline.
double finish(const Document &doc, Id id, const char *role, bool x) {
    const auto &body = *doc.bodies().at(id);
    const Id face = doc.wallGraph()->walls.at(id).roles.faces.at(role);
    const auto &boundary = body.surface.faces.at(face).loops.front();
    const auto coordinate = [&](Id vertex) {
        const auto world = body.transform.point(body.surface.vertices.at(vertex));
        return x ? world.x : world.y;
    };
    const double value = coordinate(boundary.front());
    for (Id vertex : boundary)
        check(std::abs(coordinate(vertex) - value) < tolerance, "Unexpected finish plane");
    return value;
}

void joinedPlan(const char *example) {
    Document doc;
    const Id south = createWall(doc, WallPointNode{0, 0}, WallPointNode{10, 0}, .2);
    const auto first = doc.wallGraph()->walls.at(south);
    const Id east = createWall(doc, first.end, WallPointNode{10, 6}, .2);
    const Id north = createWall(doc, doc.wallGraph()->walls.at(east).end, WallPointNode{0, 6}, .2);
    const Id west = createWall(doc, doc.wallGraph()->walls.at(north).end, first.start, .2);
    const Id divider = createWall(doc, WallTeeNode{south, 4}, WallTeeNode{north, 6}, .2);
    const Id paint = createMaterial(doc, "Finish", {.3f, .2f, .1f});
    assignMaterial(doc, south, first.roles.faces.at("left"), paint);
    const auto insert = [&](const char *slug) {
        QFile file(QStringLiteral(SOURCE_DIR "/resources/assemblies/") + slug + ".json");
        check(file.open(QIODevice::ReadOnly), "Missing assembly source");
        const auto bundle = decodeComponentBundle(buildAssemblyBundle(file.readAll()));
        return insertLibraryComponent(doc, bundle).component;
    };
    const auto interior = insert("interior-door");
    const Id door = interior.instance;
    const Id window = insert("casement-window").instance;
    const Id sibling = placeComponent(doc, interior.definition, Transform::translation({1, 2, 0})).instance;
    setWallOpening(doc, door, {divider, WallSide::Right, WallOpeningKind::Door, 1.5, 0, .9, 2.1});
    setWallOpening(doc, window, {divider, WallSide::Left, WallOpeningKind::Window, 4, .8, 1, 1.2});

    const auto areas = [&](const Document &model, double left, double right) {
        const double depth = finish(model, north, "left", false) - finish(model, south, "left", false);
        const double a = finish(model, divider, "left", true) - finish(model, west, "left", true);
        const double b = finish(model, east, "left", true) - finish(model, divider, "right", true);
        check(std::abs(depth * a - left) < tolerance && std::abs(depth * b - right) < tolerance &&
                  model.wallGraph()->walls.size() == 5, "Wrong shared wall or net areas");
    };
    areas(doc, 22.04, 33.64);
    if (example) {
        QFile file(QString::fromLocal8Bit(example));
        const auto bytes = encodeContainer(doc);
        check(file.open(QIODevice::WriteOnly | QIODevice::NewOnly) &&
                  file.write(bytes) == bytes.size() && file.flush(), "Cannot write plan fixture");
    }
    const auto before = doc.readSnapshot();
    const auto position = doc.history().position;
    const auto prepared = doc.prepareEdit([&](Document &d) { slideWall(d, divider, -1); });
    areas(prepared.snapshot(), 27.84, 27.84);
    check(doc.bodies() == before.bodies(), "Preparing slide mutated live bodies");
    doc.applyPrepared(prepared);
    check(doc.history().position == position + 1, "Slide must publish once");
    for (Id id : {south, east, north, west, sibling})
        check(doc.bodies().at(id) == before.bodies().at(id), "Unrelated record replaced");
    for (Id id : {door, window})
        check(std::abs((doc.worldTransform(id).point({}) - before.worldTransform(id).point({})).x - 1)
                  < tolerance, "Opening did not follow the shared wall");
    auto copy = decodeContainer(encodeContainer(doc));
    areas(copy, 27.84, 27.84);
    check(copy.wallGraph() == doc.wallGraph(), "Graph changed on reopen");
    doc.undo();
    areas(doc, 22.04, 33.64);
    refused(doc, [&] { slideWall(doc, divider, -6); });
    refused(doc, [&] { moveWallNode(doc, first.end, WallPointNode{0, 0}); });
    refused(doc, [&] { detachWallEnd(doc, divider, true, {4, .1}); });
    refused(doc, [&] { doc.transform(divider, Transform::translation({1, 0, 0})); });
    refused(doc, [&] { doc.transform(door, Transform::translation({1, 0, 0})); });
    refused(doc, [&] { doc.erase(south); });
    refused(doc, [&] { doc.erase(window); });
    doc.redo();
    areas(doc, 27.84, 27.84);
    setEntityState(doc, divider, {}, true);
    refused(doc, [&] { slideWall(doc, divider, .25); });
    refused(doc, [&] { detachWallOpening(doc, door); });
    doc.undo();
    slideWall(doc, divider, 1);
    areas(doc, 22.04, 33.64);
}

void detachCorner() {
    Document doc;
    const auto a = createWall(doc, WallPointNode{0, 0}, WallPointNode{6, 0}, .2);
    const Id corner = doc.wallGraph()->walls.at(a).end;
    const auto b = createWall(doc, corner, WallPointNode{6, 6}, .3);
    const auto roles = doc.wallGraph()->walls.at(b).roles;
    moveWallNode(doc, corner, WallPointNode{6.5, .25});
    const auto shared = doc.readSnapshot();
    auto floor = doc.nextWallNodeId();
    detachWallEnd(doc, b, true, {6.5, 1});
    check(doc.wallGraph()->walls.at(b).start == floor && doc.wallGraph()->walls.at(b).roles == roles,
          "Detach lost wall identity");
    for (int i = 0; i < 2; ++i) {
        doc.undo();
        check(doc.bodies() == shared.bodies() && doc.nextWallNodeId() == floor + 1 &&
                  doc.wallGraph()->walls.at(b).start == corner, "Corner undo lost allocator or join");
        doc.redo();
        check(doc.wallGraph()->walls.at(b).start == floor, "Redo allocated a different node");
    }
    doc.undo();
    detachWallEnd(doc, b, true, {6.5, 1.2});
    check(doc.wallGraph()->walls.at(b).start == floor + 1 && !doc.canRedo(),
          "A new branch recycled a retired node");
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        check(argc == 1 || (argc == 3 && std::string(argv[1]) == "--write-example"),
              "Usage: wall_plan_tests [--write-example FILE]");
        joinedPlan(argc == 3 ? argv[2] : nullptr);
        detachCorner();
        std::cout << "Two-room plan, mixed divider, atomic refusals and corner history passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
