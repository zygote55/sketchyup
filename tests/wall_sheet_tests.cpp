#include "core/annotations.hpp"
#include "core/drawing_sheets.hpp"
#include "core/scenes.hpp"
#include "core/wall_rooms.hpp"
#include "io/document_io.hpp"
#include "io/drawing_items.hpp"
#include "io/sheet_export.hpp"
#include "wall_opening_fixture.hpp"
#include "wall_sheet_fixture.hpp"
#include <QGuiApplication>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace sketchy;
namespace {
void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

void near(double actual, double expected, const char *message) {
    check(std::abs(actual - expected) < tolerance, message);
}

struct LinkedPlan {
    Id sheet{}, view{};
};

LinkedPlan createPlan(Document &doc, Vec3 target) {
    SceneSnapshot scene;
    scene.camera =
        SceneCamera{.target = target, .yaw = 0, .pitch = 90, .distance = 20, .orthographic = true};
    const auto sceneId = createScene(doc, "Plan", scene);
    const auto sheet = createDrawingSheet(doc, "Ground floor", {420, 297}, "A-101");
    DrawingViewRecord view;
    view.name = "Floor plan";
    view.sheet = sheet;
    view.source = {DrawingViewSourceKind::Scene, sceneId};
    view.frame = {30, 30, 300, 200};
    view.scaleDenominator = 50;
    view.hiddenLines = true;
    return {sheet, createDrawingView(doc, view)};
}

void acceptPlan(Document &doc, Id view) {
    const auto status = evaluateDrawingView(doc, view);
    check(status.state == DrawingViewState::Stale && status.fingerprint.size() == 64,
          "The linked plan has an evaluation to accept");
    acceptDrawingViews(doc, {{view, {doc.revision(), status.fingerprint}}});
}

const SheetExportFinding *finding(const SheetExportPreflight &preflight, std::string_view code) {
    const auto found = std::ranges::find(preflight.findings, code, &SheetExportFinding::code);
    return found == preflight.findings.end() ? nullptr : &*found;
}

Id dimension(Document &doc, LinkedPlan plan, AnnotationAnchor a, AnnotationAnchor b,
             DrawingDimensionOrientation orientation = DrawingDimensionOrientation::Aligned) {
    DrawingDimensionItem item;
    item.view = plan.view;
    item.anchors = {a, b};
    item.orientation = orientation;
    item.offsetMm = 8;
    const auto mapping = *drawingViewMapping(doc, plan.view).projection;
    for (size_t i = 0; i < item.anchors.size(); ++i) {
        const auto p = mapping.worldToSheet(item.anchors[i].fallback);
        item.lastMm[i] = {p.x, p.y};
    }
    return createDrawingItem(doc, plan.sheet, item);
}

Id label(Document &doc, LinkedPlan plan, AnnotationAnchor anchor) {
    DrawingLabelItem item;
    item.text = "Wall span";
    item.textAt = {65, 62};
    item.target.kind = DrawingLabelTargetKind::View;
    item.target.view = plan.view;
    item.target.anchor = anchor;
    const auto p = drawingViewMapping(doc, plan.view).projection->worldToSheet(anchor.fallback);
    item.target.lastMm = {p.x, p.y};
    return createDrawingItem(doc, plan.sheet, item);
}

const WallTopologyRoles &roles(const Document &doc, Id wall) {
    return doc.wallGraph()->walls.at(wall).roles;
}

void moveSharedWallAndAccept() {
    Document doc;
    const auto walls = test::createTwoRoomWallFixture(doc);
    const auto door = test::createWallOpeningFixture(doc).door;
    setWallOpening(doc, door,
                   {walls.divider, WallSide::Right, WallOpeningKind::Door, 1.5, 0, .9, 2.1});
    const auto plan = createPlan(doc, {5, 3, 0});
    const auto outside =
        vertexAnchor(doc, walls.west, roles(doc, walls.west).vertices.at("end/right/top"));
    const auto shared = vertexAnchor(doc, walls.divider,
                                     roles(doc, walls.divider).vertices.at("start/left/top"));
    const auto item =
        dimension(doc, plan, outside, shared, DrawingDimensionOrientation::Horizontal);
    const auto jambRole = "door/" + std::to_string(door) + "/right/low-bottom";
    const auto jamb = vertexAnchor(doc, walls.divider, roles(doc, walls.divider).vertices.at(jambRole));
    const auto leader = label(doc, plan, jamb);
    AnnotationRecord marker;
    marker.name = "Jamb";
    marker.kind = AnnotationKind::Label;
    marker.text = "Jamb";
    marker.anchors = {jamb};
    const auto annotation = createAnnotation(doc, marker);

    acceptPlan(doc, plan.view);
    const auto accepted = *doc.drawingViews().at(plan.view)->accepted;
    const auto initialItem = evaluateDrawingItem(doc, item);
    const auto initialRooms = deriveWallRooms(doc);
    check(initialRooms.rooms.size() == 2 && !preflightSheetExport(doc, {}).blocked(),
          "Both rooms share a current plan");

    slideWall(doc, walls.divider, -1);
    const auto moved = evaluateDrawingItem(doc, item);
    check(moved.state == DrawingItemState::Current && moved.valueMetres && initialItem.valueMetres,
          "Room dimension remains associative");
    near(*moved.valueMetres - *initialItem.valueMetres, 1., "Room dimension follows the shared wall");
    check(roles(doc, walls.divider).vertices.at(jambRole) == jamb.entity,
          "Opening keeps its native projection ID");
    near(evaluateDrawingItem(doc, leader).anchors[0].world.x - jamb.fallback.x, 1.,
         "Sheet leader follows the opening");
    near(measureAnnotation(doc, *doc.annotations().at(annotation)).anchors[0].point.x -
             jamb.fallback.x,
         1., "Model annotation follows the opening");
    const auto movedRooms = deriveWallRooms(doc);
    check(movedRooms.rooms.size() == 2, "The divider preserves both rooms");
    for (const auto &room : movedRooms.rooms)
        near(room.signedNetArea, 27.84, "Room boundary follows the shared wall");

    const auto stale = evaluateDrawingView(doc, plan.view);
    check(stale.state == DrawingViewState::Stale && stale.fingerprint != accepted.fingerprint &&
              *doc.drawingViews().at(plan.view)->accepted == accepted,
          "The linked plan updates and preserves its last explicit acceptance");
    const auto blocked = preflightSheetExport(doc, {});
    const auto *changed = finding(blocked, "viewChanged");
    check(blocked.revision == doc.revision() && blocked.blocked() && changed &&
              changed->views == std::vector{plan.view} && !finding(blocked, "itemBroken"),
          "Preflight blocks the changed plan at the current revision");
    SheetExportOptions asIs;
    asIs.allowChanged = true;
    const auto override = preflightSheetExport(doc, asIs);
    const auto *optedIn = finding(override, "viewChanged");
    check(!override.blocked() && optedIn && optedIn->optedIn &&
              *doc.drawingViews().at(plan.view)->accepted == accepted,
          "Export opt-in leaves acceptance untouched");

    doc.undo();
    check(evaluateDrawingView(doc, plan.view).state == DrawingViewState::Current &&
              evaluateDrawingItem(doc, item).text == initialItem.text,
          "Undo restores the accepted view and dimension");
    doc.redo();
    check(evaluateDrawingView(doc, plan.view).fingerprint == stale.fingerprint &&
              evaluateDrawingItem(doc, item).text == moved.text,
          "Redo restores the changed view and dimension");

    acceptPlan(doc, plan.view);
    auto reloaded = decodeContainer(encodeContainer(doc));
    const auto current = preflightSheetExport(reloaded, {});
    check(evaluateDrawingView(reloaded, plan.view).state == DrawingViewState::Current &&
              !current.blocked() && !finding(current, "viewChanged") &&
              evaluateDrawingItem(reloaded, item).text == moved.text,
          "Reopening keeps acceptance and the updated dimension");
    check(renderSheetsPdf(reloaded, {}).bytes.startsWith("%PDF-"),
          "The reviewed linked plan exports");
}

void splitAndRetiredAnchorsRequireReview() {
    Document doc;
    const auto wall = createWall(doc, WallPointNode{0, 0}, WallPointNode{8, 0}, .2);
    const auto door = test::createWallOpeningFixture(doc).door;
    const auto plan = createPlan(doc, {4, 0, 0});
    const auto floor = roles(doc, wall).edges.at("floor/right");
    const auto original = edgeAnchor(doc, wall, floor, .65);
    const auto end = vertexAnchor(doc, wall, roles(doc, wall).vertices.at("end/right/bottom"));
    const auto splitDimension = dimension(doc, plan, original, end);
    const WallOpening opening{wall, WallSide::Right, WallOpeningKind::Door, 3, 0, .9, 2.1};
    setWallOpening(doc, door, opening);
    const auto split = evaluateDrawingItem(doc, splitDimension);
    check(roles(doc, wall).edges.at("floor/right") == floor &&
              split.state == DrawingItemState::Broken &&
              split.anchors[0].state == AnchorState::Ambiguous &&
              split.anchors[0].world == original.fallback && !split.valueMetres,
          "A split span requires review even though one piece retained the old ID");

    const auto retired = edgeAnchor(doc, wall,
                                    roles(doc, wall).edges.at("floor/door/" + std::to_string(door) +
                                                               "/right"), .5);
    const auto leader = label(doc, plan, retired);
    AnnotationRecord record;
    record.name = "Floor span";
    record.kind = AnnotationKind::Label;
    record.text = "Floor span";
    record.anchors = {retired};
    const auto annotation = createAnnotation(doc, record);
    auto later = opening;
    later.station += .5;
    setWallOpening(doc, door, later);
    const auto lastGood = evaluateDrawingItem(doc, leader).anchors[0].world;
    check(length(lastGood - retired.fallback) > tolerance,
          "The span follows the opening before the role retires");
    acceptPlan(doc, plan.view);

    detachWallOpening(doc, door);
    const auto checkBroken = [&](const Document &document) {
        const auto paper = evaluateDrawingItem(document, leader);
        const auto model = measureAnnotation(document, *document.annotations().at(annotation));
        check(paper.state == DrawingItemState::Broken &&
                  paper.anchors[0].state == AnchorState::Missing &&
                  paper.anchors[0].world == lastGood && model.state == AnchorState::Missing &&
                  model.anchors[0].point == lastGood,
              "A retired span stays at its last point and does not attach to the merged floor");
        const auto &anchor = std::get<DrawingLabelItem>(document.drawingItems().at(leader)->data)
                                 .target.anchor;
        check(anchor.body == wall && anchor.entity == retired.entity,
              "Review retains the identity of the retired span");
        const auto preflight = preflightSheetExport(document, {});
        const auto *items = finding(preflight, "itemBroken");
        const auto *annotations = finding(preflight, "annotationBroken");
        check(items && items->items == std::vector{splitDimension, leader} && annotations &&
                  annotations->views == std::vector{plan.view} &&
                  annotations->severity == SheetExportSeverity::Warning &&
                  annotations->detail["annotations"].toArray().size() == 1,
              "Preflight asks for review of both paper items and the model annotation");
    };
    checkBroken(doc);
    doc.undo();
    check(evaluateDrawingItem(doc, leader).state == DrawingItemState::Current &&
              evaluateDrawingView(doc, plan.view).state == DrawingViewState::Current,
          "Undo restores the opening and its original links");
    doc.redo();
    checkBroken(doc);
    auto reopened = decodeContainer(encodeContainer(doc));
    checkBroken(reopened);
    check(evaluateDrawingItem(reopened, splitDimension).anchors[0].state == AnchorState::Ambiguous,
          "Reopening preserves ambiguity even when a projection ID still exists");

    setWallOpening(reopened, door, opening);
    checkBroken(reopened);
    acceptPlan(reopened, plan.view);
    const auto reviewed = preflightSheetExport(reopened, {});
    check(!reviewed.blocked() && finding(reviewed, "itemBroken") &&
              finding(reviewed, "annotationBroken"),
          "Accepting changed linework preserves reference review warnings");
}

void survivingSpanAfterMergeAndReorder() {
    Document doc;
    const auto wall = createWall(doc, WallPointNode{0, 0}, WallPointNode{8, 0}, .2);
    const auto fixture = test::createWallOpeningFixture(doc);
    WallOpening door{wall, WallSide::Right, WallOpeningKind::Door, 2, 0, .9, 2.1};
    setWallOpening(doc, fixture.door, door);
    door.station = 5;
    setWallOpening(doc, fixture.sibling, door);
    const auto plan = createPlan(doc, {4, 0, 0});
    const auto floor = roles(doc, wall).edges.at("floor/right");
    const auto original = edgeAnchor(doc, wall, floor, .5);
    const auto item = label(doc, plan, original);
    const auto checkReview = [&] {
        const auto current = evaluateDrawingItem(doc, item);
        check(roles(doc, wall).edges.at("floor/right") == floor &&
                  current.state == DrawingItemState::Broken &&
                  current.anchors[0].state == AnchorState::Ambiguous &&
                  current.anchors[0].world == original.fallback,
              "A changed end jamb requires review even if the start span keeps its ID");
    };
    door.station = 6.75;
    setWallOpening(doc, fixture.door, door);
    checkReview();
    doc.undo();
    check(evaluateDrawingItem(doc, item).state == DrawingItemState::Current,
          "Undoing the reorder restores the original span");
    detachWallOpening(doc, fixture.door);
    checkReview();
    const auto proposal = drawingReattachCandidates(doc, item);
    check(proposal.anchors.size() == 1 && proposal.anchors[0].anchor &&
              proposal.anchors[0].paperMm, "Reattach proposes a visible point for the ambiguous span");
    checkReview();
    auto repaired = std::get<DrawingLabelItem>(doc.drawingItems().at(item)->data);
    repaired.target.anchor = *proposal.anchors[0].anchor;
    repaired.target.lastMm = *proposal.anchors[0].paperMm;
    updateDrawingItem(doc, item, repaired);
    check(evaluateDrawingItem(doc, item).state == DrawingItemState::Current,
          "Confirming Reattach resolves the leader");
    doc.undo();
    checkReview();
}

void deletedComponentLeader(bool bound) {
    Document doc;
    const auto wall = bound ? createWall(doc, WallPointNode{0, 0}, WallPointNode{8, 0}, .2) : 0;
    const auto door = test::createWallOpeningFixture(doc).door;
    WallOpening opening{wall, WallSide::Right, WallOpeningKind::Door, 2, 0, .9, 2.1};
    if (bound)
        setWallOpening(doc, door, opening);
    const auto plan = createPlan(doc, {4, 0, 0});
    const auto member = std::ranges::find_if(doc.bodies(), [&](const auto &entry) {
        return entry.second->parent == door && !entry.second->surface.vertices.empty();
    });
    check(member != doc.bodies().end(), "Door has a geometry member");
    const auto anchor = vertexAnchor(doc, member->first, member->second->surface.vertices.begin()->first);
    const auto leader = label(doc, plan, anchor);
    const auto original = *evaluateDrawingItem(doc, leader).tipMm;
    if (bound) {
        opening.station += 1;
        setWallOpening(doc, door, opening);
    } else {
        doc.move(door, {1, 0, 0});
    }
    const auto moved = evaluateDrawingItem(doc, leader);
    const auto last = *moved.tipMm;
    near(std::abs(last[0] - original[0]), 20., "The label moved 20 mm at 1:50");
    const auto broken = [&](const Document &model) {
        const auto result = evaluateDrawingItem(model, leader);
        check(result.state == DrawingItemState::Broken &&
                  result.anchors[0].state == AnchorState::Missing &&
                  result.anchors[0].world == moved.anchors[0].world &&
                  result.anchors[0].paper == last,
              "Deleted member retains its last resolved leader point");
        const auto proposal = drawingReattachCandidates(model, leader);
        check(proposal.anchors.at(0).lastMm == last &&
                  evaluateDrawingItem(model, leader).state == DrawingItemState::Broken,
              "Reattach searches from the last position without rebinding");
    };
    if (bound)
        deleteWallOpening(doc, door);
    else
        doc.erase(door);
    broken(doc);
    doc.undo();
    check(evaluateDrawingItem(doc, leader).tipMm == last, "Undo restores the moved member");
    doc.redo();
    broken(doc);
    broken(decodeContainer(encodeContainer(doc)));
}

void drivenOpeningDimension() {
    Document doc;
    const auto wall = createWall(doc, WallPointNode{0, 0}, WallPointNode{6, 0}, .2);
    const auto door = test::createWallOpeningFixture(doc).door;
    setWallOpening(doc, door, {wall, WallSide::Right, WallOpeningKind::Door, 2, 0, .9, 2.1});
    setWallRule(doc, door, WallFixedOffset{wall, WallRuleAnchor::End, 0, -2});
    const auto plan = createPlan(doc, {3.5, 0, 0});
    const auto role = "door/" + std::to_string(door) + "/right/low-bottom";
    const auto start = vertexAnchor(doc, wall, roles(doc, wall).vertices.at("start/right/bottom"));
    const auto jamb = vertexAnchor(doc, wall, roles(doc, wall).vertices.at(role));
    const auto item = dimension(doc, plan, start, jamb);
    acceptPlan(doc, plan.view);
    const auto before = evaluateDrawingItem(doc, item);
    check(before.text == "3550", "The rule positions the jamb 3.55 m from the opposite wall end");

    moveWallNode(doc, doc.wallGraph()->walls.at(wall).end, WallPointNode{7, 0});
    near(doc.wallGraph()->openings.at(door).station, 5., "The driven opening follows the wall end");
    const auto moved = evaluateDrawingItem(doc, item);
    check(moved.state == DrawingItemState::Current && moved.text == "4550" && moved.valueMetres &&
              roles(doc, wall).vertices.at(role) == jamb.entity,
          "A native dimension measures the moved jamb from the fixed wall end");
    near(*moved.valueMetres, 4.55, "The plan measures actual solved geometry");
    check(preflightSheetExport(doc, {}).blocked(), "The driven opening changes the accepted plan");
    doc.undo();
    check(evaluateDrawingItem(doc, item).text == before.text &&
              !preflightSheetExport(doc, {}).blocked(),
          "Undo restores the solved opening dimension and accepted plan");
}
} // namespace

int main(int argc, char **argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    try {
        moveSharedWallAndAccept();
        splitAndRetiredAnchorsRequireReview();
        survivingSpanAfterMergeAndReorder();
        deletedComponentLeader(false);
        deletedComponentLeader(true);
        drivenOpeningDimension();
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
