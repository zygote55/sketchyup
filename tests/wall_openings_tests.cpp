#include "wall_opening_fixture.hpp"
#include "core/annotations.hpp"
#include "core/component_glue.hpp"
#include "core/component_regeneration.hpp"
#include "core/drawing_sheets.hpp"
#include "core/edge_appearance.hpp"
#include "core/groups.hpp"
#include "core/materials.hpp"
#include "core/scenes.hpp"
#include "core/wall_commands.hpp"
#include "geometry/solid.hpp"
#include "io/document_io.hpp"
#include <QJsonDocument>
#include <algorithm>
#include <cmath>
#include <iostream>

using namespace sketchy;

namespace {
void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

void near(double actual, double expected, const char *message) {
    check(std::abs(actual - expected) < 1e-7, message);
}

double volume(const Document &doc, Id wall) {
    const auto &body = *doc.bodies().at(wall);
    const auto shell = analyzeSolidShells(body.surface, body.topology);
    check(shell.report.status == "validated_shells" && shell.shells.size() == 1 &&
              shell.report.volume.has_value(),
          "A mixed wall has one valid shell");
    return *shell.report.volume;
}

template <class Operation>
void rejectsAtomically(Document &doc, Operation operation, const char *message) {
    const auto before = doc.readSnapshot();
    const auto history = doc.history();
    const bool redo = doc.canRedo();
    try {
        operation();
    } catch (const ValidationOracleMismatch &) {
        throw;
    } catch (const std::runtime_error &) {
        const auto after = doc.history();
        check(doc.wallGraph() == before.wallGraph() && doc.bodies() == before.bodies() &&
                  doc.instances() == before.instances() && doc.definitions() == before.definitions() &&
                  doc.hostedRecords() == before.hostedRecords() &&
                  doc.annotations() == before.annotations() && doc.drawingItems() == before.drawingItems() &&
                  doc.revision() == before.revision() && doc.nextId() == before.nextId() &&
                  doc.nextWallNodeId() == before.nextWallNodeId() &&
                  doc.nextComponentDriverId() == before.nextComponentDriverId() &&
                  after.position == history.position && after.total == history.total &&
                  after.bytes == history.bytes && doc.canRedo() == redo,
              "Rejected wall edit preserves graph, scene, allocators and history");
        return;
    }
    throw std::runtime_error(message);
}

std::vector<Vec3> worldProfile(const Document &doc, Id placement) {
    const auto &definition = *doc.definitions().at(doc.instances().at(placement)->definition);
    auto glue = resolveComponentGlue(componentVariantDefinition(definition, doc.componentVariant(placement)));
    const auto pose = doc.worldTransform(placement);
    for (auto &point : glue.profile)
        point = pose.point(point);
    return glue.profile;
}

void checkProfile(const Document &doc, Id placement, const Transform &wallFrame, Vec3 low,
                  Vec3 high) {
    auto profile = worldProfile(doc, placement);
    check(profile.size() == 4, "Placement retains a rectangular glue profile");
    const auto toLocal = wallFrame.inverse();
    for (auto &point : profile) {
        point = toLocal.point(point);
        near(point.y, low.y, "Placement lies on the directed hosting side");
    }
    const auto [left, right] = std::ranges::minmax_element(profile, {}, &Vec3::x);
    const auto [sill, head] = std::ranges::minmax_element(profile, {}, &Vec3::z);
    near(left->x, low.x, "Low jamb matches the cut");
    near(right->x, high.x, "High jamb matches the cut");
    near(sill->z, low.z, "Profile sill matches the cut");
    near(head->z, high.z, "Profile head matches the cut");
}

struct MixedFixture {
    Document doc;
    Id wall = createWall(doc, WallPointNode{0, 0}, WallPointNode{7, 0}, .2,
                         WallJustification::Center, 3, .4);
    test::WallOpeningFixture placements = test::createWallOpeningFixture(doc);
    WallOpening door{wall, WallSide::Right, WallOpeningKind::Door, 2, 0, .9, 2.1};
    WallOpening window{wall, WallSide::Left, WallOpeningKind::Window, 4.5, .8, 1, 1.2};

    void bind() {
        setWallOpening(doc, placements.door, door);
        setWallOpening(doc, placements.window, window);
    }

    const WallTopologyRoles &roles() const { return doc.wallGraph()->walls.at(wall).roles; }
};

void mixedCutsAndHistory() {
    MixedFixture f;
    auto &doc = f.doc;
    const auto [door, window, sibling] = f.placements;
    const auto uncutFloor = f.roles().faces.at("floor");
    const auto floorMaterial = createMaterial(doc, "Floor finish", {0.4f, 0.4f, 0.3f});
    assignMaterial(doc, f.wall, uncutFloor, floorMaterial);
    f.bind();
    near(volume(doc, f.wall), 4.2 - .2 * (.9 * 2.1 + 1. * 1.2), "Door and window cut exactly once");
    check(doc.hostedComponents().hosts.empty() && doc.hostedComponents().attachments.empty(),
          "Wall graph owns both bindings");
    checkProfile(doc, door, doc.worldTransform(f.wall), {1.55, -.1, 0}, {2.45, -.1, 2.1});
    checkProfile(doc, window, doc.worldTransform(f.wall), {4, .1, .8}, {5, .1, 2});

    const auto doorRole = "door/" + std::to_string(door);
    const auto windowRole = "window/" + std::to_string(window);
    const Id jamb = f.roles().faces.at(doorRole + "/low");
    const Id sill = f.roles().faces.at(windowRole + "/sill");
    const Id vertex = f.roles().vertices.at(doorRole + "/right/low-bottom");
    const Id floor = f.roles().faces.at("floor/" + doorRole);
    check(doc.bodies().at(f.wall)->faceMaterials.at(floor).front == floorMaterial,
          "Split floor retains appearance on the new piece");
    const auto paint = createMaterial(doc, "Reveal paint", {.7f, .2f, .1f});
    assignMaterial(doc, f.wall, jamb, paint);
    assignMaterial(doc, f.wall, sill, paint);
    const auto &edgeIds = f.roles().edges;
    const Id edge = edgeIds.at(doorRole + "/right/low-bottom:" + doorRole + "/right/low-top");
    setEdgeAppearance(doc, {{f.wall, SelectionKind::Edge, edge}}, f.wall, true, {}, {});

    const auto &members = doc.instances().at(door)->members;
    const Id doorBody = std::ranges::find_if(members, [&](const auto &entry) {
        return entry.second != door;
    })->second;
    const Id doorVertex = std::ranges::max_element(doc.bodies().at(doorBody)->surface.vertices, {},
                                      [](const auto &vertex) { return vertex.second.x; })->first;
    const auto wallAnchor = vertexAnchor(doc, f.wall, vertex);
    const auto doorAnchor = vertexAnchor(doc, doorBody, doorVertex);
    AnnotationRecord measurement;
    measurement.name = "Door clearance";
    measurement.anchors = {wallAnchor, doorAnchor};
    const Id marker = createAnnotation(doc, measurement);

    SceneSnapshot scene;
    scene.camera = SceneCamera{.yaw = 0, .pitch = 90, .distance = 20, .orthographic = true};
    const Id sceneId = createScene(doc, "Plan", scene);
    const Id sheet = createDrawingSheet(doc, "Openings", {420, 297});
    DrawingViewRecord view;
    view.name = "Plan";
    view.sheet = sheet;
    view.source = {DrawingViewSourceKind::Scene, sceneId};
    view.frame = {20, 20, 200, 150};
    view.scaleDenominator = 50;
    DrawingDimensionItem dimension;
    dimension.view = createDrawingView(doc, view);
    dimension.anchors = {wallAnchor, doorAnchor};
    dimension.offsetMm = 8;
    const Id item = createDrawingItem(doc, sheet, dimension);
    const auto checkAnchors = [&] {
        const auto expectedWall = vertexAnchor(doc, f.wall, vertex);
        const auto expectedDoor = vertexAnchor(doc, doorBody, doorVertex);
        const auto &anchors = doc.annotations().at(marker)->anchors;
        const auto &paper = std::get<DrawingDimensionItem>(doc.drawingItems().at(item)->data).anchors;
        check(anchors[0] == expectedWall && anchors[1] == expectedDoor,
              "Model anchors refresh their fallback against the complete edit");
        const auto wallPoint = resolveAnnotationAnchor(doc, paper[0]);
        const auto doorPoint = resolveAnnotationAnchor(doc, paper[1]);
        check(wallPoint.state == AnchorState::Resolved && wallPoint.point == expectedWall.fallback &&
                  doorPoint.state == AnchorState::Resolved && doorPoint.point == expectedDoor.fallback,
              "Paper anchors resolve to the current wall and placement points");
    };

    const auto original = doc.readSnapshot();
    const auto revision = doc.revision();
    auto wider = f.door;
    wider.width = 1.2;
    setWallOpening(doc, door, wider);
    check(doc.revision() == revision + 1, "Door resize publishes a single revision");
    check(doc.instances().at(door)->overrides.at("width") ==
              ParameterValue{ParameterQuantity{quantizeParameterLength(1.2), {1, 0}}},
          "Door width is an instance-scoped R093 override");
    check(doc.instances().at(sibling) == original.instances().at(sibling) &&
              doc.bodies().at(sibling) == original.bodies().at(sibling) &&
              doc.instances().at(window) == original.instances().at(window) &&
              doc.bodies().at(window) == original.bodies().at(window) &&
              doc.definitions() == original.definitions() && doc.nextId() == original.nextId(),
          "Door resize preserves sibling and window records, definitions and allocator");
    for (const auto &[memberId, bodyId] : doc.instances().at(sibling)->members)
        check(doc.bodies().at(bodyId) == original.bodies().at(bodyId),
              "Door resize preserves every materialized sibling member");
    near(volume(doc, f.wall), 4.2 - .2 * (1.2 * 2.1 + 1. * 1.2), "Wider door removes more material");
    checkProfile(doc, door, doc.worldTransform(f.wall), {1.4, -.1, 0}, {2.6, -.1, 2.1});
    checkAnchors();

    const Id end = doc.wallGraph()->walls.at(f.wall).end;
    moveWallNode(doc, end, WallPointNode{7, 1});
    checkProfile(doc, door, doc.worldTransform(f.wall), {1.4, -.1, 0}, {2.6, -.1, 2.1});
    checkProfile(doc, window, doc.worldTransform(f.wall), {4, .1, .8}, {5, .1, 2});
    checkAnchors();
    const auto &body = *doc.bodies().at(f.wall);
    check(f.roles().faces.at(doorRole + "/low") == jamb && f.roles().faces.at(windowRole + "/sill") == sill &&
              f.roles().vertices.at(doorRole + "/right/low-bottom") == vertex &&
              body.faceMaterials.at(jamb).front == paint && body.faceMaterials.at(sill).front == paint &&
              edgeAppearance(body, edge).hidden,
          "Motion and resize preserve opening roles and appearance");

    const auto completed = doc.readSnapshot();
    const auto bytes = encodeContainer(doc);
    const auto reopened = decodeContainer(bytes);
    check(reopened.wallGraph() == doc.wallGraph() && encodeContainer(reopened) == bytes &&
              reopened.worldTransform(door) == doc.worldTransform(door) &&
              *reopened.instances().at(door) == *doc.instances().at(door),
          "Native container retains the mixed bindings, pose, width and appearance");
    doc.undo();
    checkAnchors();
    doc.undo();
    check(doc.bodies() == original.bodies() && doc.instances() == original.instances() &&
              doc.wallGraph() == original.wallGraph(),
          "Undo restores both openings and the original parameter binding");
    checkAnchors();
    doc.redo();
    doc.redo();
    checkAnchors();
    check(doc.wallGraph() == completed.wallGraph() && doc.bodies() == completed.bodies() &&
              doc.instances() == completed.instances() && doc.annotations() == completed.annotations(),
          "Redo restores the saved graph projection");
}

void storedPoseIsChecked() {
    MixedFixture f;
    f.bind();
    auto root = QJsonDocument::fromJson(encodeDocument(f.doc)).object();
    auto bodies = root["bodies"].toArray();
    bool changed = false;
    for (qsizetype index = 0; index < bodies.size(); ++index) {
        auto body = bodies.at(index).toObject();
        if (body["id"].toString() != QString::number(f.placements.window))
            continue;
        auto pose = body["transform"].toArray();
        pose[12] = pose.at(12).toDouble() + .125;
        body["transform"] = pose;
        bodies[index] = body;
        changed = true;
        break;
    }
    check(changed, "Fixture JSON contains the bound instance root");
    root["bodies"] = bodies;
    try {
        (void)decodeDocument(QJsonDocument(root).toJson(QJsonDocument::Compact));
    } catch (const OpeningError &error) {
        check(error.code() == "HOST_ALIGNMENT", "Stale placement is rejected by graph pose validation");
        return;
    }
    throw std::runtime_error("Native reading accepted a placement inconsistent with its binding");
}

void joinedDividerMotion() {
    Document doc;
    const Id lower = createWall(doc, WallPointNode{0, 0}, WallPointNode{8, 0}, .2);
    const Id upper = createWall(doc, WallPointNode{0, 6}, WallPointNode{8, 6}, .2);
    const Id divider = createWall(doc, WallTeeNode{lower, 4}, WallTeeNode{upper, 4}, .2);
    const auto [door, window, sibling] = test::createWallOpeningFixture(doc);
    setWallOpening(doc, door, {divider, WallSide::Right, WallOpeningKind::Door, 1.6, 0, .9, 2.1});
    setWallOpening(doc, window, {divider, WallSide::Left, WallOpeningKind::Window, 4, .8, 1, 1.2});
    near(volume(doc, divider), 2.862, "Mixed tee-to-tee divider has the expected cut volume");
    const auto before = doc.readSnapshot();
    slideWall(doc, divider, 1);
    check(doc.bodies().at(lower) == before.bodies().at(lower) &&
              doc.bodies().at(upper) == before.bodies().at(upper) &&
              doc.bodies().at(sibling) == before.bodies().at(sibling),
          "Sliding a divider preserves both carriers and the unrelated door");
    for (Id placement : {door, window}) {
        const auto delta = doc.worldTransform(placement).point({}) -
                           before.worldTransform(placement).point({});
        near(length(delta - Vec3{-1, 0, 0}), 0, "Both placements follow the divider's left normal");
    }
    detachWallEnd(doc, divider, true, WallPointNode{3, .35});
    near(volume(doc, divider), 2.712, "Detached divider shortens while retaining both openings");
    checkProfile(doc, door, doc.worldTransform(divider), {1.15, -.1, 0}, {2.05, -.1, 2.1});
    checkProfile(doc, window, doc.worldTransform(divider), {3.5, .1, .8}, {4.5, .1, 2});
    doc.undo();
    doc.undo();
    check(doc.bodies() == before.bodies() && doc.wallGraph() == before.wallGraph(),
          "Undo restores both tee joins and native placement poses");
}

void operationsAndRefusals() {
    MixedFixture f;
    auto &doc = f.doc;
    const auto [door, window, sibling] = f.placements;
    f.bind();
    auto resized = f.window;
    resized.station = 5;
    resized.sill = 1;
    resized.width = 1.2;
    resized.height = 1.4;
    setWallOpening(doc, window, resized);
    checkProfile(doc, window, doc.worldTransform(f.wall), {4.4, .1, 1}, {5.6, .1, 2.4});
    near(volume(doc, f.wall), 4.2 - .2 * (.9 * 2.1 + 1.2 * 1.4), "Resized window updates the cut");
    doc.undo();

    auto overlap = f.door;
    overlap.station = 3.55;
    rejectsAtomically(doc, [&] { setWallOpening(doc, door, overlap); }, "Touching jambs must fail");
    auto offStep = f.door;
    offStep.width = .93;
    rejectsAtomically(doc, [&] { setWallOpening(doc, door, offStep); }, "R093 width step must apply");
    auto wrongHeight = f.door;
    wrongHeight.height = 2.3;
    rejectsAtomically(doc, [&] { setWallOpening(doc, door, wrongHeight); }, "Door profile must match height");
    const Id end = doc.wallGraph()->walls.at(f.wall).end;
    rejectsAtomically(doc, [&] { moveWallNode(doc, end, WallPointNode{4.75, 0}); }, "Wall cap must clear window");
    rejectsAtomically(doc, [&] { doc.transform(window, Transform::translation({1, 0, 0})); },
                      "Direct pose mutation must fail while bound");
    rejectsAtomically(doc, [&] { doc.erase(door); }, "Direct placement deletion must fail while bound");
    check(doc.canRedo(), "Failed opening operations preserve the pending window resize");

    doc.redo();
    const auto windowPose = doc.worldTransform(window);
    setEntityState(doc, window, {}, true);
    rejectsAtomically(doc, [&] { detachWallOpening(doc, window); }, "Locked placement cannot be detached");
    setEntityState(doc, window, {}, false);
    detachWallOpening(doc, window);
    check(!doc.wallGraph()->openings.contains(window) && doc.instances().contains(window) &&
              doc.worldTransform(window) == windowPose,
          "Detach restores wall material and keeps the free placement at its current pose");
    near(volume(doc, f.wall), 4.2 - .2 * .9 * 2.1, "Detaching only heals the window");
    deleteWallOpening(doc, door);
    check(doc.wallGraph()->openings.empty() && !doc.bodies().contains(door) &&
              doc.instances().contains(sibling),
          "Explicit delete removes the door placement and heals its notch");
    near(volume(doc, f.wall), 4.2, "Deleting the last opening heals the wall");
    doc.undo();
    check(doc.wallGraph()->openings.contains(door) && doc.instances().contains(door),
          "Undo restores the deleted door and its binding");
    doc.undo();
    check(doc.wallGraph()->openings.at(window) == resized && doc.worldTransform(window) == windowPose,
          "Undo restores the detached window and its binding");
}
} // namespace

int main() {
    try {
        mixedCutsAndHistory();
        operationsAndRefusals();
        joinedDividerMotion();
        storedPoseIsChecked();
        std::cout << "Wall opening tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
