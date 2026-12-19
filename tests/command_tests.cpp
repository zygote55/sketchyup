#include "automation/commands.hpp"
#include "automation/inspection.hpp"
#include "automation/presentation_commands.hpp"
#include "automation/terrain_commands.hpp"
#include "automation/text_commands.hpp"
#include "catalog_fixtures.hpp"
#include "core/annotations.hpp"
#include "core/assets.hpp"
#include "core/component_parameters.hpp"
#include "core/components.hpp"
#include "core/drawing_item_records.hpp"
#include "core/drawing_sheets.hpp"
#include "core/face_orientation.hpp"
#include "core/groups.hpp"
#include "core/materials.hpp"
#include "core/reference_images.hpp"
#include "core/scenes.hpp"
#include "core/sections.hpp"
#include "core/tags.hpp"
#include "core/terrain.hpp"
#include "core/terrain_edit.hpp"
#include "core/wall_commands.hpp"
#include "geo/geographic.hpp"
#include "io/document_io.hpp"
#include "io/model_style_io.hpp"
#include "io/scenes_io.hpp"
#include "io/solar_io.hpp"
#include "io/style_bundle.hpp"
#include "terrain_edit_test_kinds.hpp"
#include "wall_opening_fixture.hpp"
#include <QCoreApplication>
#include <QJsonDocument>
#include <cmath>
#include <iostream>
#include <numbers>
#include <set>
using namespace sketchy;
void check(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}
template <class F> void rejects(F fn) {
    bool rejected = false;
    try {
        fn();
    } catch (const std::exception &) {
        rejected = true;
    }
    check(rejected, "Invalid command must reject");
}
// A flat 1,000-vertex face at height `level`: unique-vertex ballast.
Id ring(Document &doc, int level) {
    std::vector<Vec3> loop;
    for (int i = 0; i < 1000; ++i) {
        const auto angle = 2 * std::numbers::pi * i / 1000;
        loop.push_back({std::cos(angle), std::sin(angle), 2.0 * level});
    }
    return doc.addFace({loop});
}
ComponentResult heavyComponent(Document &doc, int rings, const std::string &name, int firstLevel) {
    std::set<Id> parts;
    for (int i = 0; i < rings; ++i)
        parts.insert(ring(doc, firstLevel + i));
    return createComponent(doc, createGroup(doc, parts, name), name);
}
// D-075, the user's scenario at small scale: two single-instance definitions of 50,000
// unique vertices each. Their sum, 100,000, is well within the 300,000 limit (R110), so every
// command is accepted and counts each definition once. The refusal at the limit that keeping
// each replaced record would cause is in document_limits_tests (draftCountsEditedDefinitionOnce).
// Each command is previewed, as `sketchyup-cli --script --preview` does, then committed.
void orphanedDefinitionCommands() {
    Document doc;
    const auto alpha = heavyComponent(doc, 50, "Alpha", 0);
    const auto beta = heavyComponent(doc, 50, "Beta", 50);
    check(doc.materializedTotals().vertices == 100000, "Two single-instance definitions fit");
    Id alphaMember = 0;
    for (const auto &[member, body] : doc.definitions().at(alpha.definition)->members)
        if (member != doc.definitions().at(alpha.definition)->root)
            alphaMember = member;
    auto request = [&](const QJsonObject &command) {
        return QJsonObject{{"apiVersion", 1},
                           {"documentId", QString::fromStdString(doc.identity())},
                           {"expectedRevision", QString::number(doc.revision())},
                           {"commands", QJsonArray{command}}};
    };
    const QJsonObject edit{
        {"command", "component.edit"},
        {"definition", QString::number(alpha.definition)},
        {"commands", QJsonArray{QJsonObject{{"command", "geometry.translate"},
                                            {"body", QString::number(alphaMember)},
                                            {"delta", QJsonArray{1, 0, 0}}}}}};
    const QJsonObject unique{{"command", "component.make_unique"},
                             {"body", QString::number(alpha.instance)}};
    const QJsonObject explode{{"command", "group.explode"},
                              {"body", QString::number(beta.instance)},
                              {"merge", false}};
    const QJsonObject edited = executeBatch(doc, request(edit));
    check(edited["removedDefinitions"].toArray().isEmpty(),
          "A component edit removes no definition");
    const auto beforePreview = encodeDocument(doc);
    previewBatch(doc, request(unique));
    check(encodeDocument(doc) == beforePreview, "Previewing make unique publishes nothing");
    const auto made = executeBatch(doc, request(unique));
    check(made["removedDefinitions"].toArray() == QJsonArray{QString::number(alpha.definition)},
          "Make unique names the replaced definition it removes");
    previewBatch(doc, request(explode));
    const auto exploded = executeBatch(doc, request(explode));
    check(exploded["removedDefinitions"].toArray() == QJsonArray{QString::number(beta.definition)},
          "Explode names the definition it removes");
    check(doc.definitions().size() == 1 && doc.instances().size() == 1 &&
              doc.materializedTotals().vertices == 100000,
          "The exploded and made-unique document keeps 100,000 unique vertices");
    doc.undo();
    doc.undo();
    doc.undo();
    check(doc.definitions().size() == 2 && doc.instances().size() == 2,
          "Undo restores the removed definitions and their placements");
}
// D-083: geometry.delete takes a context, and a group's contents go with it, as erasing the group
// as a selected context does. A child must not outlive its erased parent.
void deleteGroupCommand() {
    Document doc;
    const auto inner = doc.addFace({{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}});
    const auto nestedGroup = createGroup(doc, {inner}, "Nested");
    const auto outer = createGroup(doc, {nestedGroup}, "Outer");
    const auto sibling = doc.addFace({{{3, 0, 0}, {4, 0, 0}, {4, 1, 0}, {3, 1, 0}}});
    Document erased = doc;
    auto request = [](const Document &target, const QJsonObject &command) {
        return QJsonObject{{"apiVersion", 1},
                           {"documentId", QString::fromStdString(target.identity())},
                           {"expectedRevision", QString::number(target.revision())},
                           {"commands", QJsonArray{command}}};
    };
    const auto snapshot = doc.readSnapshot();
    executeBatch(doc,
                 request(doc, {{"command", "geometry.delete"}, {"body", QString::number(outer)}}));
    check(!doc.bodies().contains(outer) && !doc.bodies().contains(nestedGroup) &&
              !doc.bodies().contains(inner),
          "Deleting a group removes its whole subtree");
    check(doc.bodies().contains(sibling) && doc.bodies().size() == 1,
          "Deleting a group leaves its siblings in place");
    executeBatch(erased, request(erased, {{"command", "geometry.erase_selection"},
                                          {"context", "0"},
                                          {"entities",
                                           QJsonArray{QJsonObject{{"body", QString::number(outer)},
                                                                  {"kind", "context"},
                                                                  {"entity", "0"}}}}}));
    check(encodeDocument(doc) == encodeDocument(erased),
          "geometry.delete on a group leaves the same document as erasing it as a context");
    doc.undo();
    check(doc.bodies().size() == snapshot.bodies().size(),
          "One undo restores the deleted group and its contents");
    for (const auto &[id, body] : snapshot.bodies())
        check(*doc.bodies().at(id) == *body, "One undo restores every body record it removed");
    check(doc.bodies().at(inner)->parent == nestedGroup &&
              doc.bodies().at(nestedGroup)->parent == outer,
          "Undo restores the parent links of the restored subtree");
    executeBatch(doc, request(doc, {{"command", "geometry.delete"},
                                    {"body", QString::number(nestedGroup)}}));
    check(doc.bodies().contains(outer) && doc.bodies().at(outer)->parent == 0 &&
              !doc.bodies().contains(nestedGroup) && !doc.bodies().contains(inner) &&
              doc.bodies().contains(sibling),
          "Deleting a nested group keeps its ancestors and removes only its own subtree");
}
// D-095: a command that names an entity the document lacks is refused as NOT_FOUND and names it.
// No refusal carries the raw text of a failed `.at()` lookup ("map::at"), and a refused batch
// changes nothing.
void missingReferenceCommands() {
    Document doc;
    doc.addFace({{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}});
    auto batch = [&](QJsonArray commands) {
        return QJsonObject{{"apiVersion", 1},
                           {"documentId", QString::fromStdString(doc.identity())},
                           {"expectedRevision", QString::number(doc.revision())},
                           {"commands", commands}};
    };
    executeBatch(doc, batch({QJsonObject{{"command", "material.create"},
                                         {"name", "Red"},
                                         {"color", QJsonArray{1, 0, 0}}}}));
    // Tag 1 is a tag and tag 2 is a folder, so tag.assign can name each kind.
    executeBatch(doc, batch({QJsonObject{{"command", "tag.create"}, {"name", "Walls"}}}));
    executeBatch(doc, batch({QJsonObject{
                          {"command", "tag.create"}, {"name", "Levels"}, {"folder", true}}}));
    const auto before = encodeDocument(doc);
    // The message of the refusal a one-command batch gets; a batch that succeeds fails the test.
    auto refusal = [&](QJsonObject command) {
        try {
            executeBatch(doc, batch({command}));
        } catch (const InspectionError &error) {
            const std::string message = error.what();
            check(error.code() == "NOT_FOUND",
                  "A command that names a missing entity is refused as NOT_FOUND");
            check(message.find("map::at") == std::string::npos,
                  "No refusal carries the raw map::at text");
            return message;
        }
        throw std::runtime_error("A command that names a missing entity must not succeed");
    };
    check(
        refusal(QJsonObject{
            {"command", "material.assign"}, {"body", "7"}, {"material", "1"}, {"side", "both"}}) ==
            "Body #7 does not exist",
        "material.assign names the missing body");
    check(refusal(QJsonObject{{"command", "tag.assign"}, {"body", "7"}, {"tag", "1"}}) ==
              "Body #7 does not exist",
          "tag.assign names the missing body");
    check(refusal(QJsonObject{{"command", "tag.edit"}, {"tag", "9"}, {"name", "Walls"}}) ==
              "Tag #9 does not exist",
          "tag.edit names the missing tag");
    check(refusal(QJsonObject{{"command", "material.delete"}, {"material", "9"}}) ==
              "Material #9 does not exist",
          "material.delete names the missing material");
    // A parent is not one of the named kinds, so the generic refusal applies.
    check(refusal(QJsonObject{{"command", "scene.reparent"}, {"body", "1"}, {"parent", "9"}}) ==
              "A referenced entity does not exist",
          "A missing reference outside the named kinds gets the generic refusal");
    // D-096: a tag that does not exist is NOT_FOUND, not the folder message.
    check(refusal(QJsonObject{{"command", "tag.assign"}, {"body", "1"}, {"tag", "9"}}) ==
              "Tag #9 does not exist",
          "tag.assign names the missing tag");
    const QJsonObject layout{{"command", "layout.align"}, {"placements", QJsonArray{"1"}},
                             {"frame", "0"}, {"axis", "x"}, {"anchor", "1"},
                             {"alignment", "minimum"}};
    for (const auto &patch : {QJsonObject{{"placements", QJsonArray{"1", "9"}}},
                              QJsonObject{{"frame", "9"}}, QJsonObject{{"anchor", "9"}}}) {
        auto missingLayout = layout;
        for (auto it = patch.begin(); it != patch.end(); ++it)
            missingLayout[it.key()] = it.value();
        check(refusal(missingLayout) == "Body #9 does not exist",
              "Layout names a missing placement, frame or anchor");
    }
    // D-096: a folder is still refused by the assignment check, with the folder message.
    std::string folderMessage;
    try {
        executeBatch(doc,
                     batch({QJsonObject{{"command", "tag.assign"}, {"body", "1"}, {"tag", "2"}}}));
    } catch (const std::runtime_error &error) {
        folderMessage = error.what();
    }
    check(folderMessage == "Entity tag must reference a tag, not a folder",
          "tag.assign still refuses a folder with the folder message");
    // D-096: a query that names a missing entity is refused as NOT_FOUND, naming it. The CLI's
    // --query and --query-file both run executeQuery.
    auto queryRefusal = [&](QJsonObject query) {
        try {
            executeQuery(doc, query);
        } catch (const InspectionError &error) {
            const std::string message = error.what();
            check(error.code() == "NOT_FOUND",
                  "A query that names a missing entity is refused as NOT_FOUND");
            check(message.find("map::at") == std::string::npos,
                  "No query refusal carries the raw map::at text");
            return message;
        }
        throw std::runtime_error("A query that names a missing entity must not succeed");
    };
    check(queryRefusal(QJsonObject{{"query", "geometry.inspect"}, {"body", "999"}}) ==
              "Body #999 does not exist",
          "geometry.inspect names the missing body");
    check(queryRefusal(QJsonObject{{"query", "material.sample"}, {"body", "999"}, {"face", "1"}}) ==
              "Body #999 does not exist",
          "material.sample names the missing body");
    check(queryRefusal(QJsonObject{{"query", "component.inspect"}, {"definition", "999"}}) ==
              "Component definition #999 does not exist",
          "component.inspect names the missing component definition");
    check(encodeDocument(doc) == before, "Refused commands change nothing");
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        for (auto response : {BatchResponse::Full, BatchResponse::CreatedIds}) {
            Document doc;
            const QJsonObject face{
                {"command", "geometry.face"},
                {"loops", QJsonArray{QJsonArray{QJsonArray{0, 0, 0}, QJsonArray{1, 0, 0},
                                               QJsonArray{1, 1, 0}, QJsonArray{0, 1, 0}}}}};
            const auto result = executeBatch(
                doc,
                {{"apiVersion", 1},
                 {"documentId", QString::fromStdString(doc.identity())},
                 {"expectedRevision", QString::number(doc.revision())},
                 {"commands", QJsonArray{face, face,
                                         QJsonObject{{"command", "geometry.delete"}, {"body", "1"}}}}},
                response);
            const auto refs = result["createdFaces"].toArray();
            check(refs.size() == 1 && refs[0].toObject()["body"] == "2" &&
                      refs[0].toObject()["kind"] == "face" &&
                      doc.bodies().at(2)->surface.faces.contains(
                          refs[0].toObject()["id"].toString().toULongLong()),
                  "Full and staging receipts omit created faces removed later in the batch");
        }
        Document source;
        source.addFace({{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}});
        const auto beforeQueries = encodeDocument(source);
        auto topology = executeQuery(source, {{"query", "geometry.inspect"}, {"body", "1"}});
        check(topology["edges"].toArray().size() == 4 && topology["context"] == "1",
              "Topology query exposes context-scoped edge records");
        check(executeQuery(source, {{"query", "document.describe"}}).contains("bodies"),
              "Document query registered");
        check(executeQuery(source, {{"query", "capabilities"}}).contains("commandSchemas"),
              "Capabilities query registered");
        check(executeQuery(source, {{"query", "commands.describe"}, {"name", "geometry.translate"}})
                  .contains("parameters"),
              "Command schema query registered");
        check(encodeDocument(source) == beforeQueries, "Queries never mutate model or revision");
        const QJsonObject inferenceQuery{
            {"query", "geometry.infer"},
            {"clipFromWorld", QJsonArray{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -.1, 0, 0, 0, 0, 1}},
            {"worldFromClip", QJsonArray{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -10, 0, 0, 0, 0, 1}},
            {"viewport", QJsonArray{1000, 800}},
            {"pointer", QJsonArray{503, 403}}};
        const auto inferred = executeQuery(source, inferenceQuery);
        check(!inferred["candidates"].toArray().empty() &&
                  inferred["candidates"].toArray()[0].toObject()["kind"] == "Endpoint",
              "Inference query publishes ranked logical-pixel candidates");
        check(encodeDocument(source) == beforeQueries, "Inference query is read only");
        auto directionalQuery = inferenceQuery;
        directionalQuery["anchor"] = QJsonArray{0, 0, 0};
        directionalQuery["pointer"] = QJsonArray{700, 403};
        directionalQuery["reference"] = QJsonObject{{"body", "1"}, {"edge", "1"}};
        auto directions = executeQuery(source, directionalQuery)["directions"].toArray();
        check(directions.size() >= 2, "Directional query includes axis and edge reference");
        check(encodeDocument(source) == beforeQueries, "Directional query remains read only");
        directionalQuery["reference"] = QJsonObject{{"body", "1"}, {"edge", "9999"}};
        rejects([&] { executeQuery(source, directionalQuery); });
        directionalQuery.remove("anchor");
        rejects([&] { executeQuery(source, directionalQuery); });
        auto invalidInference = inferenceQuery;
        invalidInference["radius"] = 100;
        rejects([&] { executeQuery(source, invalidInference); });
        rejects(
            [&] { executeQuery(source, {{"query", "document.describe"}, {"mutation", true}}); });
        Document guideInference;
        guideInference.addGuide(0, guideLine({}, {1, 0, 0}));
        auto guideQuery = inferenceQuery;
        guideQuery["anchor"] = QJsonArray{0, 0, 0};
        guideQuery["pointer"] = QJsonArray{700, 403};
        guideQuery["reference"] = QJsonObject{{"body", "1"}, {"guide", "1"}};
        auto guideResults = executeQuery(guideInference, guideQuery);
        check(guideResults["candidates"].toArray()[0].toObject()["entityType"] == "guide" &&
                  guideResults["directions"].toArray().size() == 2,
              "Guide query exposes acquisition and typed parallel direction");
        guideQuery["includeGuides"] = false;
        rejects([&] { executeQuery(guideInference, guideQuery); });
        guideQuery.remove("reference");
        check(executeQuery(guideInference, guideQuery)["candidates"].toArray().empty(),
              "CLI hidden guides do not acquire");
        guideQuery["includeGuides"] = "false";
        rejects([&] { executeQuery(guideInference, guideQuery); });
        const QJsonObject sweep{
            {"apiVersion", 1},
            {"documentId", QString::fromStdString(source.identity())},
            {"expectedRevision", QString::number(source.revision())},
            {"commands", QJsonArray{QJsonObject{{"command", "geometry.push_pull"},
                                                {"body", "1"},
                                                {"face", "5"},
                                                {"distance", 2}}}}};
        const auto historyBefore = source.historyBytes();
        auto preview = executeQuery(source, {{"query", "geometry.preview"}, {"batch", sweep}});
        check(preview["status"] == "preview" &&
                  preview["geometry"].toObject()["1"].toObject()["faces"].toArray().size() == 6,
              "Preview includes prospective topology");
        check(encodeDocument(source) == beforeQueries && source.historyBytes() == historyBefore,
              "Preview never changes source records, revision or history");
        auto committed = source;
        auto applied = executeBatch(committed, sweep);
        check(applied["changes"] == preview["changes"] &&
                  applied["document"] == preview["document"],
              "Preview and commit agree at the same revision");
        auto previewReopened = decodeContainer(encodeContainer(committed));
        check(encodeDocument(previewReopened) == encodeDocument(committed),
              "Push/pull container round trip");
        committed.undo();
        rejects([&] { previewBatch(committed, sweep); });
        Document transformedDrawing;
        const auto context =
            transformedDrawing.addFace({{{0, 0, 0}, {4, 0, 0}, {4, 4, 0}, {0, 4, 0}}});
        transformedDrawing.transform(context, Transform::translation({5, 6, 7}) *
                                                  Transform::scaling({2, 3, 1}));
        const QJsonObject worldRectangle{{"command", "geometry.rectangle"},
                                         {"body", QString::number(context)},
                                         {"space", "world"},
                                         {"origin", QJsonArray{6, 7, 7}},
                                         {"normal", QJsonArray{0, 0, 1}},
                                         {"xAxis", QJsonArray{1, 1, 0}},
                                         {"width", 2},
                                         {"height", 1}};
        auto worldRequest = [&](QJsonObject command) {
            return QJsonObject{
                {"apiVersion", 1},
                {"documentId", QString::fromStdString(transformedDrawing.identity())},
                {"expectedRevision", QString::number(transformedDrawing.revision())},
                {"commands", QJsonArray{command}}};
        };
        executeBatch(transformedDrawing, worldRequest(worldRectangle));
        bool foundWorldArea = false;
        for (const auto &[id, face] : transformedDrawing.bodies().at(context)->surface.faces)
            foundWorldArea |= std::abs(transformedDrawing.worldArea(context, id) - 2) < 1e-6;
        check(foundWorldArea,
              "World-space rotated rectangle retains dimensions in nonuniform context");
        auto drawingReopened = decodeContainer(encodeContainer(transformedDrawing));
        check(encodeDocument(drawingReopened) == encodeDocument(transformedDrawing),
              "Plane drawing topology and transform persist");
        auto malformedRectangle = worldRectangle;
        malformedRectangle["space"] = "screen";
        const auto drawingBefore = encodeDocument(transformedDrawing);
        rejects([&] { executeBatch(transformedDrawing, worldRequest(malformedRectangle)); });
        check(encodeDocument(transformedDrawing) == drawingBefore,
              "Invalid drawing space rejects atomically");
        QJsonObject circle{{"command", "geometry.circle"},
                           {"body", "1"},
                           {"space", "world"},
                           {"center", QJsonArray{9, 11, 7}},
                           {"normal", QJsonArray{0, 0, 1}},
                           {"xAxis", QJsonArray{1, 0, 0}},
                           {"radius", 1},
                           {"segments", 24}};
        const auto circleRequest = worldRequest(circle);
        const auto circlePreview = previewBatch(transformedDrawing, circleRequest);
        const auto circleResult = executeBatch(transformedDrawing, circleRequest);
        check(circlePreview["changes"] == circleResult["changes"],
              "Curve preview and commit agree");
        auto curveBody = transformedDrawing.bodies().at(1);
        check(curveBody->curves.size() == 1, "World circle creates one analytic record");
        const auto &curve = curveBody->curves.begin()->second;
        const auto transform = transformedDrawing.worldTransform(1);
        for (unsigned i = 0; i <= 24; ++i)
            check(std::abs(length(transform.point(curve.point(i * 2 * std::acos(-1) / 24)) -
                                  Vec3{9, 11, 7}) -
                           1) < tolerance,
                  "Affine local frame retains world circle radius under nonuniform transform");
        const auto queried =
            executeQuery(transformedDrawing, {{"query", "geometry.inspect"}, {"body", "1"}});
        check(queried["curves"].toArray().size() == 1,
              "Inspection publishes curve parameters and edges");
        const auto oldCurveId = curveBody->curves.begin()->first;
        circle["radius"] = 1.5;
        const auto amended = executeAmend(transformedDrawing, transformedDrawing.amendmentStamp(),
                                          worldRequest(circle));
        check(transformedDrawing.bodies().at(1)->curves.size() == 1 &&
                  transformedDrawing.bodies().at(1)->curves.begin()->first > oldCurveId,
              "Curve amendment keeps one record and reserves retired IDs");
        check(amended["changes"]
                  .toObject()["1"]
                  .toObject()["curves"]
                  .toObject()["deleted"]
                  .toArray()
                  .contains(QString::number(oldCurveId)),
              "Amendment reports retired curve identity");
        check(encodeDocument(decodeContainer(encodeContainer(transformedDrawing))) ==
                  encodeDocument(transformedDrawing),
              "Transformed analytic curve persists exactly");
        transformedDrawing.undo();
        check(transformedDrawing.bodies().at(1)->curves.empty(),
              "Amended curve remains one undo item");
        Document guided;
        guided.addFace({{{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}}});
        guided.transform(1, Transform::translation({2, 3, 4}) * Transform::scaling({-2, 3, 1}));
        auto guideRequest = [&](QJsonArray commands) {
            return QJsonObject{{"apiVersion", 1},
                               {"documentId", QString::fromStdString(guided.identity())},
                               {"expectedRevision", QString::number(guided.revision())},
                               {"commands", commands}};
        };
        QJsonObject worldGuide{{"command", "guide.line"},
                               {"body", "1"},
                               {"space", "world"},
                               {"origin", QJsonArray{2, 3, 4}},
                               {"direction", QJsonArray{1, 0, 0}}};
        const auto beforeGuide = encodeDocument(guided);
        auto guidePreview = previewBatch(guided, guideRequest({worldGuide}));
        check(encodeDocument(guided) == beforeGuide, "Guide preview is read only");
        auto guideResult = executeBatch(guided, guideRequest({worldGuide}));
        check(guidePreview["changes"] == guideResult["changes"], "Guide preview and commit agree");
        const auto guideId = guided.bodies().at(1)->guides.begin()->first;
        QJsonObject offset{{"command", "guide.offset"},
                           {"body", "1"},
                           {"space", "world"},
                           {"guide", QString::number(guideId)},
                           {"normal", QJsonArray{0, 0, 1}},
                           {"distance", .9}};
        executeBatch(guided, guideRequest({offset}));
        const auto shifted = guided.bodies().at(1)->guides.rbegin()->second;
        check(length(guided.worldTransform(1).point(shifted.origin) - Vec3{2, 3.9, 4}) < tolerance,
              "World offset remains 0.9 m under mirrored nonuniform context");
        const auto inspection =
            executeQuery(guided, {{"query", "geometry.inspect"}, {"body", "1"}});
        check(inspection["guides"].toArray().size() == 2 &&
                  guided.bodies().at(1)->surface.faces.size() == 1,
              "Guide query remains distinct from faces");
        const auto measureBaseline = encodeDocument(guided);
        const auto distance = executeQuery(guided, {{"query", "geometry.measure_distance"},
                                                    {"start", QJsonArray{2, 3, 4}},
                                                    {"end", QJsonArray{2, 3.9, 4}}});
        check(std::abs(distance["distance"].toDouble() - .9) < tolerance &&
                  distance["units"] == "m",
              "Read-only tape measurement query");
        const auto angle = executeQuery(guided, {{"query", "geometry.measure_angle"},
                                                 {"origin", QJsonArray{0, 0, 0}},
                                                 {"first", QJsonArray{1, 0, 0}},
                                                 {"second", QJsonArray{0, -1, 0}},
                                                 {"normal", QJsonArray{0, 0, 1}}});
        check(std::abs(angle["angle"].toDouble() + std::acos(-1) * .5) < tolerance &&
                  encodeDocument(guided) == measureBaseline,
              "Signed protractor query never mutates");
        auto badGuide = worldGuide;
        badGuide["direction"] = QJsonArray{0, 0, 0};
        rejects([&] { executeBatch(guided, guideRequest({worldGuide, badGuide})); });
        check(encodeDocument(guided) == measureBaseline,
              "Invalid guide batch rolls back atomically");
        badGuide = worldGuide;
        badGuide["space"] = "screen";
        rejects([&] { executeBatch(guided, guideRequest({badGuide})); });
        Document newFaceDoc = source;
        newFaceDoc.extrude(1, 5, 2);
        Id newFaceCap = 0;
        for (const auto &[id, face] : newFaceDoc.bodies().at(1)->surface.faces)
            if (newFaceDoc.bodies().at(1)->surface.normal(id).z > .99)
                newFaceCap = id;
        const auto newFaceBaseline = encodeDocument(newFaceDoc);
        QJsonObject newFaceCommand{{"command", "geometry.push_pull"},
                                   {"body", "1"},
                                   {"face", QString::number(newFaceCap)},
                                   {"distance", 1},
                                   {"newFace", 1}};
        auto newFaceRequest = [&] {
            return QJsonObject{{"apiVersion", 1},
                               {"documentId", QString::fromStdString(newFaceDoc.identity())},
                               {"expectedRevision", QString::number(newFaceDoc.revision())},
                               {"commands", QJsonArray{newFaceCommand}}};
        };
        rejects([&] { executeBatch(newFaceDoc, newFaceRequest()); });
        check(encodeDocument(newFaceDoc) == newFaceBaseline, "New-face flag requires a boolean");
        newFaceCommand["newFace"] = true;
        const auto oldCapLoop = newFaceDoc.bodies().at(1)->surface.faces.at(newFaceCap);
        executeBatch(newFaceDoc, newFaceRequest());
        check(newFaceDoc.bodies().at(1)->surface.faces.at(newFaceCap) == oldCapLoop,
              "Public push/pull new-face mode retains source cap identity");
        Document selected = source;
        selected.addGuide(1, guidePoint({0, 0, 1}));
        const auto selectedGuide = selected.bodies().at(1)->guides.rbegin()->first;
        auto selectedRequest = [&](QJsonArray entities) {
            return QJsonObject{
                {"apiVersion", 1},
                {"documentId", QString::fromStdString(selected.identity())},
                {"expectedRevision", QString::number(selected.revision())},
                {"commands", QJsonArray{QJsonObject{{"command", "geometry.erase_selection"},
                                                    {"entities", entities}}}}};
        };
        const QJsonObject selectedFace{{"body", "1"}, {"kind", "face"}, {"entity", "5"}};
        const QJsonObject selectedPoint{
            {"body", "1"}, {"kind", "guide"}, {"entity", QString::number(selectedGuide)}};
        const auto selectionBaseline = encodeDocument(selected);
        for (const auto &bad :
             QJsonArray{QJsonObject{{"body", "1"}, {"kind", "edge"}, {"entity", "01"}},
                        QJsonObject{{"body", "1"}, {"kind", "face"}, {"entity", "999"}},
                        QJsonObject{{"body", "1"}, {"kind", "context"}, {"entity", 0}},
                        QJsonObject{{"body", "1"}, {"kind", "vertex"}, {"entity", "1"}},
                        QJsonObject{
                            {"body", "1"}, {"kind", "face"}, {"entity", "5"}, {"unknown", true}}}) {
            rejects([&] { executeBatch(selected, selectedRequest({selectedFace, bad})); });
            check(encodeDocument(selected) == selectionBaseline,
                  "Invalid nested selection is rejected atomically");
        }
        rejects([&] { executeBatch(selected, selectedRequest({selectedFace, selectedFace})); });
        const auto selectionRevision = selected.revision();
        executeBatch(selected, selectedRequest({selectedFace, selectedPoint}));
        check(selected.revision() == selectionRevision + 1 &&
                  selected.bodies().at(1)->surface.faces.empty() &&
                  selected.bodies().at(1)->guides.empty(),
              "Public typed deletion commits face and guide together");
        selected.undo();
        check(selected.bodies().at(1)->surface.faces.contains(5) &&
                  selected.bodies().at(1)->guides.contains(selectedGuide),
              "One undo restores a public mixed deletion");
        QJsonArray matrix;
        for (auto value : Transform::translation({2, 0, 0}).m)
            matrix.append(value);
        Document transformedSelection = source;
        const auto transformBaseline = encodeDocument(transformedSelection);
        QJsonObject transformCommand{
            {"command", "geometry.transform_selection"},
            {"matrix", matrix},
            {"entities", QJsonArray{QJsonObject{{"body", "1"}, {"kind", "face"}, {"entity", "5"}}}},
            {"copy", true}};
        auto transformRequest = [&] {
            return QJsonObject{
                {"apiVersion", 1},
                {"documentId", QString::fromStdString(transformedSelection.identity())},
                {"expectedRevision", QString::number(transformedSelection.revision())},
                {"commands", QJsonArray{transformCommand}}};
        };
        const auto copyPreview = previewBatch(transformedSelection, transformRequest());
        check(encodeDocument(transformedSelection) == transformBaseline &&
                  copyPreview["copies"].toArray().size() == 1,
              "Scoped copy preview reports new identities without editing the source");
        const auto goodTransform = transformCommand;
        for (auto bad :
             QJsonArray{QJsonObject{{"copy", 1}}, QJsonObject{{"space", "screen"}},
                        QJsonObject{{"matrix", QJsonArray{1, 2, 3}}},
                        QJsonObject{{"entities",
                                     QJsonArray{QJsonObject{
                                         {"body", "1"}, {"kind", "vertex"}, {"entity", "01"}}}}},
                        QJsonObject{{"entities", QJsonArray{QJsonObject{{"body", "1"},
                                                                        {"kind", "face"},
                                                                        {"entity", "5"},
                                                                        {"unknown", 0}}}}}}) {
            transformCommand = goodTransform;
            const auto fields = bad.toObject();
            for (auto it = fields.begin(); it != fields.end(); ++it)
                transformCommand[it.key()] = it.value();
            rejects([&] { executeBatch(transformedSelection, transformRequest()); });
            check(encodeDocument(transformedSelection) == transformBaseline,
                  "Malformed transform rejects atomically");
        }
        transformCommand = goodTransform;
        const auto copyResult = executeBatch(transformedSelection, transformRequest());
        const auto copyIds = copyResult["copies"].toArray()[0].toObject();
        const auto copiedFace = copyIds["faces"].toObject()["5"].toString().toULongLong();
        check(copyIds["sourceBody"] == "1" && copyIds["body"] == "1" && copiedFace > 5 &&
                  transformedSelection.bodies().at(1)->surface.faces.contains(copiedFace) &&
                  transformedSelection.bodies().size() == 1,
              "Public raw copy returns new subentity mappings inside the same context");
        transformedSelection.undo();
        check(transformedSelection.bodies().at(1)->surface.faces.size() == 1,
              "One undo removes a scoped copy");
        transformedSelection.addWire(0, {0, 0, 0}, {1, 0, 0});
        const auto child = transformedSelection.bodies().rbegin()->first;
        transformedSelection.transform(child, Transform::translation({0, 3, 0}), 1);
        transformCommand["copy"] = false;
        transformCommand["entities"] =
            QJsonArray{QJsonObject{{"body", "1"}, {"kind", "context"}, {"entity", "0"}}};
        const auto hierarchyPreview = previewBatch(transformedSelection, transformRequest());
        const auto childGeometry =
            hierarchyPreview["geometry"].toObject()[QString::number(child)].toObject();
        check(!childGeometry.isEmpty() && childGeometry["worldTransform"].toArray()[12] == 2 &&
                  childGeometry["worldTransform"].toArray()[13] == 3,
              "Parent-transform preview includes unchanged child meshes at their new world frame");
        Document arrayDoc = source;
        QJsonObject arrayCommand{{"command", "geometry.array_selection"},
                                 {"entities", goodTransform["entities"]},
                                 {"mode", "linear"},
                                 {"delta", QJsonArray{2, 0, 0}},
                                 {"count", 3}};
        auto arrayRequest = [&] {
            return QJsonObject{{"apiVersion", 1},
                               {"documentId", QString::fromStdString(arrayDoc.identity())},
                               {"expectedRevision", QString::number(arrayDoc.revision())},
                               {"commands", QJsonArray{arrayCommand}}};
        };
        const auto arrayBaseline = encodeDocument(arrayDoc);
        const auto arrayPreview = previewBatch(arrayDoc, arrayRequest());
        check(encodeDocument(arrayDoc) == arrayBaseline &&
                  arrayPreview["copies"].toArray().size() == 3 &&
                  arrayPreview["copies"].toArray()[2].toObject()["instance"] == 3,
              "Array preview is private and labels ordered copy instances");
        const auto validArray = arrayCommand;
        for (auto patch : QJsonArray{QJsonObject{{"count", 0}}, QJsonObject{{"count", 101}},
                                     QJsonObject{{"count", 1.5}}, QJsonObject{{"count", "3"}},
                                     QJsonObject{{"divide", 1}}, QJsonObject{{"mode", "unknown"}},
                                     QJsonObject{{"axis", QJsonArray{0, 0, 1}}}}) {
            arrayCommand = validArray;
            const auto object = patch.toObject();
            for (auto it = object.begin(); it != object.end(); ++it)
                arrayCommand[it.key()] = it.value();
            rejects([&] { executeBatch(arrayDoc, arrayRequest()); });
            check(encodeDocument(arrayDoc) == arrayBaseline,
                  "Malformed array preserves document and IDs");
        }
        arrayCommand = validArray;
        executeBatch(arrayDoc, arrayRequest());
        check(arrayDoc.bodies().at(1)->surface.faces.size() == 4,
              "Array command creates exact copy count");
        arrayDoc.undo();
        check(arrayDoc.bodies().at(1)->surface.faces.size() == 1, "Public array is one undo item");
        Document exploded = source;
        exploded.addFace({{{1, 0, 0}, {2, 0, 0}, {2, 1, 0}, {1, 1, 0}}});
        exploded.paint(2, {.1f, .2f, .9f});
        createGroup(exploded, {2});
        auto explodeRequest = [&](QJsonObject command) {
            return QJsonObject{{"apiVersion", 1},
                               {"documentId", QString::fromStdString(exploded.identity())},
                               {"expectedRevision", QString::number(exploded.revision())},
                               {"commands", QJsonArray{command}}};
        };
        const auto intact = encodeDocument(exploded);
        rejects([&] {
            executeBatch(
                exploded,
                explodeRequest({{"command", "group.explode"}, {"body", "3"}, {"merge", 1}}));
        });
        rejects([&] {
            executeBatch(exploded, explodeRequest({{"command", "geometry.merge_context"},
                                                   {"context", "0"},
                                                   {"members", QJsonArray{"1", "2"}}}));
        });
        check(encodeDocument(exploded) == intact, "Invalid merge requests preserve the document");
        const auto explosion =
            executeBatch(exploded, explodeRequest({{"command", "group.explode"}, {"body", "3"}}));
        check(exploded.bodies().size() == 1 &&
                  exploded.bodies().at(1)->surface.vertices.size() == 6 &&
                  exploded.bodies().at(1)->faceColors.size() == 1 &&
                  explosion["transfers"].toArray().size() == 2,
              "Public explode welds colored geometry and returns typed transfers");
        exploded.undo();
        check(exploded.bodies().size() == 3 && exploded.bodies().at(2)->parent == 3,
              "Public explode plus consolidation is one undo");
        executeBatch(
            exploded,
            explodeRequest({{"command", "group.explode"}, {"body", "3"}, {"merge", false}}));
        check(exploded.bodies().size() == 2 && exploded.bodies().at(1)->surface.faces.size() == 1,
              "Boundary-only explode is explicitly available");
        Document componentCopy = source;
        createGroup(componentCopy, {1});
        auto definition = std::make_shared<ComponentDefinition>();
        definition->id = 1;
        definition->root = 2;
        definition->nextMemberId = 3;
        definition->members = componentCopy.bodies();
        auto binding = std::make_shared<ComponentInstance>();
        binding->definition = 1;
        binding->members = {{1, 1}, {2, 2}};
        Edit bind{"Bind public component fixture", {}};
        bind.definitions.push_back({1, nullptr, definition});
        bind.instances.push_back({2, nullptr, binding});
        componentCopy.apply(bind, componentCopy.revision());
        const auto description = executeQuery(componentCopy, {{"query", "document.describe"}});
        check(description["definitions"].toArray().size() == 1 &&
                  description["instances"].toArray()[0].toObject()["definition"] == "1",
              "Document query exposes canonical definitions and instance bindings");
        const QJsonObject componentArray{
            {"apiVersion", 1},
            {"documentId", QString::fromStdString(componentCopy.identity())},
            {"expectedRevision", QString::number(componentCopy.revision())},
            {"commands",
             QJsonArray{QJsonObject{
                 {"command", "geometry.array_selection"},
                 {"mode", "linear"},
                 {"count", 2},
                 {"delta", QJsonArray{2, 0, 0}},
                 {"entities",
                  QJsonArray{QJsonObject{{"body", "2"}, {"kind", "context"}, {"entity", "0"}}}}}}}};
        const auto componentPreview = previewBatch(componentCopy, componentArray);
        check(componentCopy.instances().size() == 1 &&
                  componentPreview["document"].toObject()["instances"].toArray().size() == 3,
              "Component array preview includes bindings without publishing");
        executeBatch(componentCopy, componentArray);
        check(componentCopy.instances().size() == 3 && componentCopy.definitions().size() == 1,
              "Public array publication retains shared component definitions");
        componentCopy.undo();
        check(componentCopy.instances().size() == 1,
              "Public component array undoes bindings and scene records together");
        Document componentWorkflow = source;
        auto componentCommand = [&](const QJsonObject &command) {
            return executeBatch(
                componentWorkflow,
                {{"apiVersion", 1},
                 {"documentId", QString::fromStdString(componentWorkflow.identity())},
                 {"expectedRevision", QString::number(componentWorkflow.revision())},
                 {"commands", QJsonArray{command}}});
        };
        const auto componentCreated =
            componentCommand({{"command", "component.create"}, {"body", "1"}});
        check(componentCreated["createdDefinitions"].toArray() == QJsonArray{"1"} &&
                  componentCreated["componentOperations"].toArray()[0].toObject()["instance"] ==
                      "1",
              "Component creation reports separate definition and placement identities");
        componentCommand(
            {{"command", "component.instance"}, {"definition", "1"}, {"matrix", matrix}});
        auto shared = QJsonObject{
            {"command", "component.edit"},
            {"definition", "1"},
            {"commands",
             QJsonArray{QJsonObject{
                 {"command", "geometry.insert_edges"},
                 {"body", "2"},
                 {"origin", QJsonArray{0, 0, 0}},
                 {"normal", QJsonArray{0, 0, 1}},
                 {"edges", QJsonArray{QJsonArray{QJsonArray{.5, 0, 0}, QJsonArray{.5, 1, 0}}}}}}}};
        const auto beforeShared = encodeDocument(componentWorkflow);
        const QJsonObject sharedBatch{
            {"apiVersion", 1},
            {"documentId", QString::fromStdString(componentWorkflow.identity())},
            {"expectedRevision", QString::number(componentWorkflow.revision())},
            {"commands", QJsonArray{shared}}};
        const auto sharedPreview = previewBatch(componentWorkflow, sharedBatch);
        check(encodeDocument(componentWorkflow) == beforeShared,
              "Shared component preview preserves document, identity and revision");
        const auto sharedResult = componentCommand(shared);
        check(sharedResult["document"] == sharedPreview["document"] &&
                  sharedResult["changes"] == sharedPreview["changes"],
              "Shared component preview and commit have identical instances and lineage");
        check(componentWorkflow.bodies().at(2)->surface.faces.size() == 2 &&
                  componentWorkflow.bodies().at(4)->surface.faces.size() == 2 &&
                  sharedResult["changes"]
                          .toObject()["4"]
                          .toObject()["faces"]
                          .toObject()["descendants"]
                          .toObject()["5"]
                          .toArray()
                          .size() == 2,
              "Explicit shared command scope updates every instance with typed lineage");
        const auto sharedSnapshot = encodeDocument(componentWorkflow);
        rejects([&] {
            componentCommand(
                {{"command", "geometry.translate"}, {"body", "2"}, {"delta", QJsonArray{0, 0, 1}}});
        });
        auto recursive = shared;
        recursive["commands"] = QJsonArray{shared};
        rejects([&] { componentCommand(recursive); });
        check(encodeDocument(componentWorkflow) == sharedSnapshot,
              "Unscoped and recursively scoped edits reject atomically");
        rejects([&] {
            componentCommand({{"command", "component.instance"},
                              {"definition", "1"},
                              {"matrix", QJsonArray{1, 0}}});
        });
        rejects([&] {
            componentCommand(
                {{"command", "component.edit"},
                 {"definition", "1"},
                 {"commands", QJsonArray{QJsonObject{{"command", "geometry.translate"},
                                                     {"body", "4"},
                                                     {"delta", QJsonArray{0, 0, 1}}}}}});
        });
        componentCommand({{"command", "scene.state"}, {"body", "3"}, {"locked", true}});
        const auto lockedShared = encodeDocument(componentWorkflow);
        rejects([&] {
            componentCommand(
                {{"command", "component.edit"},
                 {"definition", "1"},
                 {"commands", QJsonArray{QJsonObject{{"command", "geometry.translate"},
                                                     {"body", "2"},
                                                     {"delta", QJsonArray{0, 0, 1}}}}}});
        });
        check(encodeDocument(componentWorkflow) == lockedShared,
              "A locked peer rejects public shared commands without changing any instance");
        componentWorkflow.undo();
        componentCommand({{"command", "component.make_unique"}, {"body", "3"}});
        componentCommand({{"command", "component.edit"},
                          {"definition", "2"},
                          {"commands", QJsonArray{QJsonObject{{"command", "geometry.translate"},
                                                              {"body", "2"},
                                                              {"delta", QJsonArray{0, 0, 1}}}}}});
        check(componentWorkflow.worldTransform(4).point({}).z == 1 &&
                  componentWorkflow.worldTransform(2).point({}).z == 0,
              "Public make-unique isolates the selected instance's subsequent shared edit");
        const auto inspected =
            executeQuery(componentWorkflow, {{"query", "component.inspect"}, {"definition", "2"}});
        check(inspected["scope"] == "definition" && inspected["members"].toArray().size() == 2 &&
                  inspected["instances"].toArray() == QJsonArray{"3"},
              "Definition inspection exposes canonical member IDs and affected instances");
        componentCommand({{"command", "group.explode"}, {"body", "3"}});
        check(!componentWorkflow.instances().contains(3) &&
                  componentWorkflow.instances().contains(1),
              "Explode removes only the selected component binding");
        componentWorkflow.undo();
        componentCommand({{"command", "geometry.erase_selection"},
                          {"entities", QJsonArray{QJsonObject{
                                           {"body", "3"}, {"kind", "context"}, {"entity", "0"}}}}});
        check(componentWorkflow.instances().size() == 1 && !componentWorkflow.bodies().contains(4),
              "Typed deletion removes component members and binding in one batch");
        componentWorkflow.undo();
        check(componentWorkflow.instances().size() == 2 && componentWorkflow.bodies().contains(4),
              "Component deletion undo restores sharing and placed records");
        const auto componentRoundTrip = decodeContainer(encodeContainer(componentWorkflow));
        check(encodeDocument(componentRoundTrip) == encodeDocument(componentWorkflow),
              "Public shared edits and unique definitions survive exact container round trips");
        Document sharedAmend = source;
        createComponent(sharedAmend, 1);
        placeComponent(sharedAmend, 1, Transform::translation({3, 0, 0}));
        const auto amendBaseline = sharedAmend.bodies();
        auto sharedSweep = [&](double distance) {
            return QJsonObject{
                {"apiVersion", 1},
                {"documentId", QString::fromStdString(sharedAmend.identity())},
                {"expectedRevision", QString::number(sharedAmend.revision())},
                {"commands",
                 QJsonArray{QJsonObject{
                     {"command", "component.edit"},
                     {"definition", "1"},
                     {"commands", QJsonArray{QJsonObject{{"command", "geometry.push_pull"},
                                                         {"body", "2"},
                                                         {"face", "5"},
                                                         {"distance", distance}}}}}}}};
        };
        executeBatch(sharedAmend, sharedSweep(.2));
        const auto amendment = sharedAmend.amendmentStamp();
        previewAmend(sharedAmend, amendment, sharedSweep(.4));
        executeAmend(sharedAmend, amendment, sharedSweep(.4));
        for (auto body : {2, 4}) {
            double height = 0;
            for (const auto &[vertex, point] : sharedAmend.bodies().at(body)->surface.vertices)
                height = std::max(height, point.z);
            check(std::abs(height - .4) < tolerance,
                  "Shared numeric amendment replaces geometry in every instance");
        }
        sharedAmend.undo();
        for (const auto &[id, body] : amendBaseline)
            check(sharedAmend.bodies().at(id)->surface.faces == body->surface.faces &&
                      sharedAmend.bodies().at(id)->surface.vertices == body->surface.vertices,
                  "Shared numeric amendment retains one-undo behavior");
        Document info;
        const auto infoBody = info.addFace({{{0, 0, 0}, {2, 0, 0}, {2, 3, 0}, {0, 3, 0}}});
        const auto infoStamp = info.saveStamp();
        const auto openInfo = executeQuery(info, {{"query", "entity.inspect"}, {"body", "1"}});
        check(openInfo["world"].toObject()["volume"].isNull() &&
                  openInfo["solid"].toObject()["status"] == "open_boundary" &&
                  info.isCurrentSnapshot(infoStamp),
              "Open-geometry info is read-only and reports null volume");
        info.extrude(infoBody, 5, 4);
        const auto solidInfo = executeQuery(info, {{"query", "entity.inspect"}, {"body", "1"}});
        check(solidInfo["world"].toObject()["volume"] == 24 &&
                  solidInfo["parent"].toObject()["bounds"].toObject()["dimensions"].toArray() ==
                      QJsonArray{2, 3, 4},
              "Entity query exposes solid volume and explicit parent dimensions");
        const auto infoBytes = encodeDocument(info);
        rejects([&] {
            executeQuery(info, {{"query", "entity.inspect"}, {"body", "1"}, {"kind", "face"}});
        });
        rejects([&] {
            executeQuery(info, {{"query", "entity.inspect"}, {"body", "1"}, {"entity", "5"}});
        });
        rejects([&] {
            executeBatch(
                info, {{"apiVersion", 1},
                       {"documentId", QString::fromStdString(info.identity())},
                       {"expectedRevision", QString::number(info.revision())},
                       {"commands", QJsonArray{QJsonObject{{"command", "entity.position"},
                                                           {"body", "1"},
                                                           {"position", QJsonArray{2, 3, 4}}},
                                               QJsonObject{{"command", "entity.dimensions"},
                                                           {"body", "1"},
                                                           {"dimensions", QJsonArray{2, 0, 4}}}}}});
        });
        check(encodeDocument(info) == infoBytes,
              "Invalid dimension batch rolls back its earlier placement change");
        const auto swatch = createMaterial(info, "Query glass", {.2f, .4f, .6f}, .5f);
        assignMaterial(info, infoBody, Id{5}, swatch, false, true);
        const auto sampleStamp = info.saveStamp();
        const auto sample =
            executeQuery(info, {{"query", "material.sample"}, {"body", "1"}, {"face", "5"}});
        check(sample["front"].toObject()["material"] == "0" &&
                  sample["back"].toObject()["material"] == QString::number(swatch) &&
                  sample["back"].toObject()["opacity"] == .5 && info.isCurrentSnapshot(sampleStamp),
              "Material sampling is read-only and distinguishes sides");
        check(executeQuery(info, {{"query", "materials.describe"}})["materials"].toArray().size() ==
                  1,
              "Swatch query exposes in-model material table");
        const auto beforeMaterialFailure = encodeDocument(info);
        rejects([&] {
            executeBatch(info,
                         {{"apiVersion", 1},
                          {"documentId", QString::fromStdString(info.identity())},
                          {"expectedRevision", QString::number(info.revision())},
                          {"commands", QJsonArray{QJsonObject{{"command", "material.edit"},
                                                              {"material", QString::number(swatch)},
                                                              {"opacity", .8}},
                                                  QJsonObject{{"command", "material.assign"},
                                                              {"body", "1"},
                                                              {"material", "999"}}}}});
        });
        check(encodeDocument(info) == beforeMaterialFailure,
              "Rejected assignment rolls back earlier global swatch edits");
        Document assetDoc;
        auto assetBatch = [&](QJsonArray commands) {
            return executeBatch(assetDoc,
                                {{"apiVersion", 1},
                                 {"documentId", QString::fromStdString(assetDoc.identity())},
                                 {"expectedRevision", QString::number(assetDoc.revision())},
                                 {"commands", commands}});
        };
        const auto assetCreated = assetBatch({QJsonObject{{"command", "asset.missing"},
                                                          {"name", "Lost texture"},
                                                          {"mediaType", "image/png"}},
                                              QJsonObject{{"command", "material.create"},
                                                          {"name", "Textured"},
                                                          {"color", QJsonArray{1, 1, 1}},
                                                          {"asset", "1"}}});
        check(assetCreated["createdAssets"].toArray() == QJsonArray{"1"} &&
                  executeQuery(assetDoc, {{"query", "materials.describe"}})["materials"]
                          .toArray()[0]
                          .toObject()["assetStatus"] == "missing",
              "Public material query explicitly reports missing referenced assets");
        const auto assetStamp = assetDoc.saveStamp();
        const auto assetQuery = executeQuery(assetDoc, {{"query", "assets.describe"}});
        check(assetQuery["assets"].toArray()[0].toObject()["missing"] == true &&
                  assetDoc.isCurrentSnapshot(assetStamp),
              "Asset manifest query is read-only");
        assetBatch({QJsonObject{{"command", "asset.replace"}, {"asset", "1"}, {"data", "AAEC"}}});
        check(executeQuery(assetDoc, {{"query", "materials.describe"}})["materials"]
                      .toArray()[0]
                      .toObject()["assetStatus"] == "present",
              "Resolving bytes updates material resource status without rebinding identity");
        const auto beforeAssetFailure = encodeDocument(assetDoc);
        rejects([&] {
            assetBatch(
                {QJsonObject{
                     {"command", "asset.replace"}, {"asset", "1"}, {"data", QJsonValue::Null}},
                 QJsonObject{{"command", "material.edit"}, {"material", "1"}, {"asset", "999"}}});
        });
        check(encodeDocument(assetDoc) == beforeAssetFailure,
              "Invalid binding rolls back a preceding asset replacement");
        assetDoc.undo();
        check(!assetDoc.assets().at(1)->payload, "Resolution has one undo step");
        assetDoc.undo();
        check(assetDoc.assets().empty() && assetDoc.materials().empty(),
              "Combined asset and material creation undoes atomically");
        auto wireframeStyle = ModelStyle{};
        wireframeStyle.mode = ModelStyleMode::Wireframe;
        SceneSnapshot savedCamera;
        savedCamera.camera = SceneCamera{};
        const auto cameraJson = encodeSceneSnapshot(savedCamera);
        SolarSettings solarStudy; solarStudy.enabled = true;
        QJsonArray cases{
            QJsonObject{{"command", "document.solar"}, {"solar", encodeSolarSettings(solarStudy)}},
            QJsonObject{{"command", "text.create"}, {"name", "Text"}, {"text", "O"},
                        {"family", "DejaVu Sans"}, {"height", .2}, {"allowSubstitution", true}},
            QJsonObject{{"command", "text.update"}, {"body", "2"}, {"text", "B"}},
            QJsonObject{{"command", "text.bake"}, {"body", "2"}},
            QJsonObject{{"command", "annotation.create"}, {"name", "Dimension"}, {"kind", "distance"},
                        {"anchors", QJsonArray{QJsonObject{{"kind", "point"}, {"space", "world"}, {"point", QJsonArray{0,0,0}}},
                                               QJsonObject{{"kind", "point"}, {"space", "world"}, {"point", QJsonArray{1,0,0}}}}}},
            QJsonObject{{"command", "annotation.update"}, {"annotation", "1"}, {"text", "Updated"}},
            QJsonObject{{"command", "annotation.delete"}, {"annotation", "1"}},
            QJsonObject{{"command", "section.create"}, {"name", "Cut"}, {"context", "0"},
                        {"space", "local"}, {"plane", QJsonObject{{"normal", QJsonArray{0,0,1}}, {"offset", -.5}}}},
            QJsonObject{{"command", "section.update"}, {"section", "1"}, {"name", "Updated"}, {"context", "0"},
                        {"space", "local"}, {"plane", QJsonObject{{"normal", QJsonArray{1,0,0}}, {"offset", -1}}},
                        {"fill", false}, {"edges", true}, {"color", QJsonArray{.2,.3,.4}}},
            QJsonObject{{"command", "section.delete"}, {"section", "1"}},
            QJsonObject{{"command", "section.activate"}, {"context", "0"}, {"section", "1"}},
            QJsonObject{{"command", "saved_scene.create"}, {"name", "New"}, {"snapshot", cameraJson}},
            QJsonObject{{"command", "saved_scene.rename"}, {"scene", "1"}, {"name", "Renamed"}},
            QJsonObject{{"command", "saved_scene.update"}, {"scene", "1"}, {"snapshot", cameraJson}},
            QJsonObject{{"command", "saved_scene.reorder"}, {"order", QJsonArray{"2", "1"}}},
            QJsonObject{{"command", "saved_scene.delete"}, {"scene", "1"}},
            QJsonObject{{"command", "saved_scene.recall"}, {"scene", "1"}},
            QJsonObject{
                {"command", "camera_path.create"},
                {"name", "Orbit"},
                {"keyframes", QJsonArray{"1", "2"}},
                {"timing",
                 QJsonObject{{"framesPerSecond", 24}, {"transitionSteps", 2}, {"holdSteps", 1}}}},
            QJsonObject{{"command", "camera_path.update"}, {"path", "1"}, {"name", "Renamed"}},
            QJsonObject{{"command", "camera_path.delete"}, {"path", "1"}},
            QJsonObject{{"command", "render_preset.create"},
                        {"name", "Draft"},
                        {"width", 64},
                        {"height", 64},
                        {"samples", 1},
                        {"seed", 0},
                        {"engine", "cycles"}},
            QJsonObject{{"command", "render_preset.update"}, {"preset", "1"}, {"width", 80}},
            QJsonObject{{"command", "render_preset.delete"}, {"preset", "1"}},
            QJsonObject{{"command", "drawing_sheet.create"}, {"name", "Sheet"}, {"paper", QJsonObject{{"widthMm", 420}, {"heightMm", 297}}}},
            QJsonObject{{"command", "drawing_sheet.rename"}, {"sheet", "1"}, {"name", "Renamed"}},
            QJsonObject{{"command", "drawing_sheet.resize"}, {"sheet", "1"},
                        {"paper", QJsonObject{{"widthMm", 594}, {"heightMm", 420}}}},
            QJsonObject{{"command", "drawing_sheet.reorder"}, {"order", QJsonArray{"2", "1"}}},
            QJsonObject{{"command", "drawing_sheet.delete"}, {"sheet", "1"}},
            QJsonObject{{"command", "drawing_view.create"}, {"name", "Plan"}, {"sheet", "1"},
                        {"source", QJsonObject{{"kind", "scene"}, {"scene", "1"}}},
                        {"frame", QJsonObject{{"xMm", 10}, {"yMm", 10}, {"widthMm", 200}, {"heightMm", 150}}},
                        {"scaleDenominator", 50}},
            QJsonObject{{"command", "drawing_view.update"}, {"view", "1"}, {"scaleDenominator", 20}},
            QJsonObject{{"command", "drawing_view.move"}, {"view", "1"}, {"sheet", "2"}},
            QJsonObject{{"command", "drawing_view.delete"}, {"view", "1"}},
            QJsonObject{{"command", "drawing_view.accept"}, {"view", "1"}},
            QJsonObject{{"command", "drawing_sheet.update"}, {"sheet", "1"}, {"number", "A-1"}},
            QJsonObject{{"command", "drawing_item.create"}, {"sheet", "1"}, {"kind", "text"},
                        {"data", QJsonObject{{"frame", QJsonObject{{"xMm", 10}, {"yMm", 10}, {"widthMm", 50}, {"heightMm", 10}}},
                                             {"text", "Note"}}}},
            QJsonObject{{"command", "drawing_item.update"}, {"item", "1"}, {"kind", "text"},
                        {"data", QJsonObject{{"text", "Revised"}}}},
            QJsonObject{{"command", "drawing_item.move"}, {"item", "1"}, {"sheet", "2"}},
            QJsonObject{{"command", "drawing_item.reorder"}, {"sheet", "1"}, {"order", QJsonArray{"2", "1"}}},
            QJsonObject{{"command", "drawing_item.delete"}, {"item", "1"}},
            QJsonObject{{"command", "drawing_item.reattach"}, {"item", "1"}, {"anchors", QJsonArray{}}},
            QJsonObject{{"command", "document.style"}, {"style", encodeModelStyle(wireframeStyle)}},
            QJsonObject{{"command", "document.units"}, {"units", "mm"}},
            QJsonObject{{"command", "document.purge_unused"}},
            QJsonObject{{"command", "asset.import"},
                        {"name", "Data"},
                        {"mediaType", "application/octet-stream"},
                        {"data", "AAEC"}},
            QJsonObject{
                {"command", "asset.missing"}, {"name", "Texture"}, {"mediaType", "image/png"}},
            QJsonObject{{"command", "asset.replace"}, {"asset", "1"}, {"data", "AwQF"}},
            QJsonObject{{"command", "asset.delete"}, {"asset", "1"}},
            QJsonObject{{"command", "material.create"},
                        {"name", "Glass"},
                        {"color", QJsonArray{.2, .4, .6}},
                        {"opacity", .5}},
            QJsonObject{{"command", "material.edit"}, {"material", "1"}, {"opacity", .25}},
            QJsonObject{{"command", "material.delete"}, {"material", "1"}},
            QJsonObject{{"command", "material.assign"},
                        {"body", "1"},
                        {"face", "5"},
                        {"material", "1"},
                        {"side", "back"}},
            QJsonObject{{"command", "material.map_texture"},
                        {"body", "1"},
                        {"face", "5"},
                        {"side", "both"},
                        {"space", "local"},
                        {"projection", QJsonObject{{"type", "planar"},
                                                   {"origin", QJsonArray{0, 0, 0}},
                                                   {"normal", QJsonArray{0, 0, 1}},
                                                   {"tangent", QJsonArray{1, 0, 0}},
                                                   {"width", 2},
                                                   {"height", -1}}}},
            QJsonObject{
                {"command", "entity.position"}, {"body", "1"}, {"position", QJsonArray{2, 3, 4}}},
            QJsonObject{{"command", "entity.dimensions"},
                        {"body", "1"},
                        {"dimensions", QJsonArray{8, 6, 0}}},
            QJsonObject{
                {"command", "entity.properties"},
                {"body", "1"},
                {"values", QJsonObject{{"role", "wall"}, {"height", 2.4}, {"structural", true}}}},
            QJsonObject{{"command", "tag.create"}, {"name", "Architecture"}, {"folder", true}},
            QJsonObject{
                {"command", "tag.edit"}, {"tag", "1"}, {"name", "Walls"}, {"visible", false}},
            QJsonObject{{"command", "tag.delete"}, {"tag", "1"}},
            QJsonObject{{"command", "tag.assign"}, {"body", "1"}, {"tag", "1"}},
            QJsonObject{{"command", "scene.rename"}, {"body", "1"}, {"name", "Wall"}},
            QJsonObject{{"command", "component.selection"},
                        {"context", "0"},
                        {"entities", QJsonArray{QJsonObject{
                                         {"body", "1"}, {"kind", "face"}, {"entity", "5"}}}}},
            QJsonObject{
                {"command", "component.glue"}, {"definition", "1"}, {"glue", QJsonValue::Null}},
            QJsonObject{{"command", "component.attach"},
                        {"body", "1"},
                        {"host", "1"},
                        {"face", "5"},
                        {"anchor", QJsonArray{0, 0, 0}}},
            QJsonObject{{"command", "component.bind"},
                        {"body", "1"},
                        {"host", "1"},
                        {"face", "5"},
                        {"inset", 0}},
            QJsonObject{{"command", "component.detach"}, {"body", "1"}},
            QJsonObject{{"command", "component.bake_host"}, {"body", "1"}},
            QJsonObject{{"command", "component.create"}, {"body", "1"}, {"name", "Panel"}},
            QJsonObject{{"command", "component.instance"}, {"definition", "1"}, {"matrix", matrix}},
            QJsonObject{{"command", "component.make_unique"}, {"body", "1"}},
            QJsonObject{{"command", "component.delete_definition"}, {"definition", "1"}},
            QJsonObject{{"command", "component.replace"}, {"body", "1"}, {"definition", "2"}},
            QJsonObject{{"command", "component.axes"}, {"definition", "1"}, {"matrix", matrix}},
            QJsonObject{
                {"command", "component.edit"},
                {"definition", "1"},
                {"commands",
                 QJsonArray{QJsonObject{{"command", "geometry.insert_edges"},
                                        {"body", "2"},
                                        {"origin", QJsonArray{0, 0, 0}},
                                        {"normal", QJsonArray{0, 0, 1}},
                                        {"edges", QJsonArray{QJsonArray{QJsonArray{.5, 0, 0},
                                                                        QJsonArray{.5, 1, 0}}}}}}}},
            QJsonObject{{"command", "geometry.merge_context"}, {"context", "0"}},
            QJsonObject{{"command", "group.selection"},
                        {"context", "0"},
                        {"entities", QJsonArray{QJsonObject{
                                         {"body", "1"}, {"kind", "face"}, {"entity", "5"}}}}},
            QJsonObject{
                {"command", "group.create"}, {"members", QJsonArray{"1"}}, {"name", "Assembly"}},
            QJsonObject{{"command", "group.explode"}, {"body", "2"}},
            QJsonObject{{"command", "scene.reparent"}, {"body", "1"}, {"parent", "0"}},
            QJsonObject{
                {"command", "scene.state"}, {"body", "1"}, {"locked", true}, {"hidden", true}},
            QJsonObject{{"command", "layout.align"}, {"placements", QJsonArray{"1", "2"}},
                        {"frame", "0"}, {"axis", "x"}, {"anchor", "1"}, {"alignment", "minimum"}},
            QJsonObject{{"command", "layout.distribute"}, {"placements", QJsonArray{"1", "2", "3"}},
                        {"frame", "0"}, {"axis", "x"}, {"start", "1"}, {"end", "3"}},
            QJsonObject{{"command", "geometry.face"},
                        {"loops", QJsonArray{QJsonArray{QJsonArray{0, 0, 0}, QJsonArray{1, 0, 0},
                                                        QJsonArray{0, 1, 0}}}}},
            QJsonObject{
                {"command", "geometry.insert_edges"},
                {"body", "1"},
                {"origin", QJsonArray{0, 0, 0}},
                {"normal", QJsonArray{0, 0, 1}},
                {"edges", QJsonArray{QJsonArray{QJsonArray{0, .5, 0}, QJsonArray{1, .5, 0}}}}},
            QJsonObject{{"command", "geometry.rectangle"},
                        {"body", "0"},
                        {"origin", QJsonArray{0, 0, 1}},
                        {"normal", QJsonArray{0, 0, 1}},
                        {"xAxis", QJsonArray{1, 0, 0}},
                        {"width", 2},
                        {"height", 1}},
            QJsonObject{{"command", "geometry.polygon"},
                        {"body", "0"},
                        {"origin", QJsonArray{0, 0, 1}},
                        {"normal", QJsonArray{0, 0, 1}},
                        {"xAxis", QJsonArray{1, 0, 0}},
                        {"radius", 2},
                        {"sides", 6}},
            QJsonObject{{"command", "geometry.polyline"},
                        {"body", "0"},
                        {"origin", QJsonArray{0, 0, 1}},
                        {"normal", QJsonArray{0, 0, 1}},
                        {"points",
                         QJsonArray{QJsonArray{0, 0, 1}, QJsonArray{2, 0, 1}, QJsonArray{2, 1, 1}}},
                        {"closed", false}},
            QJsonObject{{"command", "geometry.circle"},
                        {"body", "0"},
                        {"center", QJsonArray{0, 0, 0}},
                        {"normal", QJsonArray{0, 0, 1}},
                        {"xAxis", QJsonArray{1, 0, 0}},
                        {"radius", 2},
                        {"segments", 24}},
            QJsonObject{{"command", "geometry.arc_center"},
                        {"body", "0"},
                        {"center", QJsonArray{0, 0, 0}},
                        {"normal", QJsonArray{0, 0, 1}},
                        {"xAxis", QJsonArray{1, 0, 0}},
                        {"radius", 2},
                        {"startAngle", 0},
                        {"sweepAngle", 1.5},
                        {"segments", 24}},
            QJsonObject{{"command", "geometry.arc_two_points"},
                        {"body", "0"},
                        {"start", QJsonArray{-1, 0, 0}},
                        {"end", QJsonArray{1, 0, 0}},
                        {"normal", QJsonArray{0, 0, 1}},
                        {"bulge", 0.5},
                        {"segments", 24}},
            QJsonObject{{"command", "geometry.arc_three_points"},
                        {"body", "0"},
                        {"start", QJsonArray{1, 0, 0}},
                        {"through", QJsonArray{0, 1, 0}},
                        {"end", QJsonArray{-1, 0, 0}},
                        {"segments", 24}},
            QJsonObject{{"command", "geometry.pie"},
                        {"body", "0"},
                        {"center", QJsonArray{0, 0, 0}},
                        {"normal", QJsonArray{0, 0, 1}},
                        {"xAxis", QJsonArray{1, 0, 0}},
                        {"radius", 2},
                        {"startAngle", 0},
                        {"sweepAngle", 1.5},
                        {"segments", 24}},
            QJsonObject{{"command", "geometry.wire"},
                        {"body", "0"},
                        {"start", QJsonArray{0, 0, 0}},
                        {"end", QJsonArray{1, 1, 1}}},
            QJsonObject{
                {"command", "geometry.split_edge"}, {"body", "1"}, {"edge", "1"}, {"fraction", .5}},
            QJsonObject{{"command", "geometry.erase_face"}, {"body", "1"}, {"face", "5"}},
            QJsonObject{{"command", "geometry.erase_edge"}, {"body", "1"}, {"edge", "1"}},
            QJsonObject{{"command", "geometry.heal_face"},
                        {"body", "1"},
                        {"edge", "1"},
                        {"origin", QJsonArray{0, 0, 0}},
                        {"normal", QJsonArray{0, 0, 1}}},
            QJsonObject{{"command", "geometry.cleanup"}, {"body", "1"}},
            QJsonObject{
                {"command", "geometry.offset"}, {"body", "1"}, {"face", "5"}, {"distance", -.1}},
            QJsonObject{{"command", "geometry.edge_appearance"},
                        {"context", "0"},
                        {"entities", QJsonArray{QJsonObject{{"body", "1"}, {"edge", "1"}}}},
                        {"smooth", true}},
            QJsonObject{{"command", "geometry.reverse_faces"},
                        {"context", "0"},
                        {"entities", QJsonArray{QJsonObject{{"body", "1"}, {"face", "5"}}}}},
            QJsonObject{{"command", "geometry.orient_faces"},
                        {"context", "0"},
                        {"body", "1"},
                        {"face", "5"}},
            QJsonObject{{"command", "geometry.boolean"},
                        {"body", "1"},
                        {"tool", "2"},
                        {"context", "0"},
                        {"operation", "union"},
                        {"keepOperands", true}},
            QJsonObject{{"command", "geometry.trim"},
                        {"body", "1"},
                        {"tool", "2"},
                        {"context", "0"},
                        {"keepTarget", true}},
            QJsonObject{{"command", "geometry.split"},
                        {"body", "1"},
                        {"tool", "2"},
                        {"context", "0"},
                        {"keepOperands", true}},
            QJsonObject{{"command", "geometry.outer_shell"},
                        {"body", "1"},
                        {"tool", "2"},
                        {"context", "0"},
                        {"keepOperands", true}},
            QJsonObject{{"command", "geometry.intersect"},
                        {"context", "0"},
                        {"mode", "context"},
                        {"entities", QJsonArray{QJsonObject{{"body", "1"}, {"face", "5"}}}}},
            QJsonObject{{"command", "geometry.sweep"},
                        {"body", "1"},
                        {"face", "5"},
                        {"path", QJsonArray{QJsonArray{0, 0, 0}, QJsonArray{0, 0, 2}}}},
            QJsonObject{
                {"command", "geometry.push_pull"}, {"body", "1"}, {"face", "5"}, {"distance", 2}},
            QJsonObject{{"command", "geometry.extrude_isolated"},
                        {"body", "1"},
                        {"face", "5"},
                        {"distance", 2}},
            QJsonObject{{"command", "geometry.array_selection"},
                        {"entities",
                         QJsonArray{QJsonObject{{"body", "1"}, {"kind", "face"}, {"entity", "5"}}}},
                        {"mode", "linear"},
                        {"delta", QJsonArray{2, 0, 0}},
                        {"count", 3}},
            QJsonObject{{"command", "geometry.transform_selection"},
                        {"matrix", matrix},
                        {"entities", QJsonArray{QJsonObject{
                                         {"body", "1"}, {"kind", "face"}, {"entity", "5"}}}}},
            QJsonObject{
                {"command", "geometry.translate"}, {"body", "1"}, {"delta", QJsonArray{1, 0, 0}}},
            QJsonObject{{"command", "geometry.erase_selection"},
                        {"entities", QJsonArray{QJsonObject{
                                         {"body", "1"}, {"kind", "face"}, {"entity", "5"}}}}},
            QJsonObject{{"command", "geometry.delete"}, {"body", "1"}},
            QJsonObject{
                {"command", "material.color"}, {"body", "1"}, {"color", QJsonArray{.1, .2, .3}}},
            QJsonObject{{"command", "scene.transform"}, {"body", "1"}, {"matrix", matrix}},
            QJsonObject{
                {"command", "guide.point"}, {"body", "0"}, {"origin", QJsonArray{0, 0, .9}}},
            QJsonObject{{"command", "guide.line"},
                        {"body", "1"},
                        {"origin", QJsonArray{0, 0, .9}},
                        {"direction", QJsonArray{1, 0, 0}}},
            QJsonObject{{"command", "guide.angle"},
                        {"body", "1"},
                        {"origin", QJsonArray{0, 0, 0}},
                        {"normal", QJsonArray{0, -1, 0}},
                        {"xAxis", QJsonArray{1, 0, 0}},
                        {"angle", .5}},
            QJsonObject{{"command", "guide.offset"},
                        {"body", "1"},
                        {"guide", "6"},
                        {"normal", QJsonArray{0, -1, 0}},
                        {"distance", .9}},
            QJsonObject{{"command", "guide.erase"}, {"body", "1"}, {"guide", "6"}},
            QJsonObject{{"command", "guide.clear"}, {"body", "0"}}};
        cases.append(
            QJsonObject{{"command", "component.edit_instance"},
                        {"body", "1"},
                        {"commands", QJsonArray{QJsonObject{{"command", "geometry.translate"},
                                                            {"body", "2"},
                                                            {"delta", QJsonArray{.1, 0, 0}}}}}});
        cases.append(QJsonObject{{"command", "assert.clearance"},
                                 {"bodies", QJsonArray{"1", "2"}}, {"minimumDistance", .5}});
        cases.append(QJsonObject{{"command", "assert.measurement"}, {"body", "1"},
                                 {"space", "local"}, {"metric", "area"}, {"expected", 1},
                                 {"tolerance", 1e-7}});
        cases.append(QJsonObject{{"command", "assembly.roof"}});
        cases.append(QJsonObject{{"command", "assembly.stairs"}});
        cases.append(QJsonObject{{"command", "assembly.table"}});
        cases.append(QJsonObject{{"command", "assembly.cabinet"}});
        cases.append(QJsonObject{{"command","assembly.site_place"},{"body","1"},{"position",QJsonArray{10,20,30}},
                                 {"positionUnit","m"},{"frame","world"},{"yawDeltaRadians",.3}});
        const auto xy = [](double x, double y) { return QJsonObject{{"x", x}, {"y", y}}; };
        cases.append(QJsonObject{{"command", "wall.create"},
                                 {"start", xy(0, 0)}, {"end", xy(10, 0)}, {"thickness", .2},
                                 {"justification", "left"}, {"height", 4}, {"elevation", 1}});
        cases.append(QJsonObject{{"command", "wall.move_node"}, {"node", "1"},
                                 {"position", xy(-1, 0)}});
        cases.append(QJsonObject{{"command", "wall.detach_end"}, {"wall", "1"}, {"end", "start"},
                                 {"position", xy(4, .5)}});
        cases.append(QJsonObject{{"command", "wall.slide"}, {"wall", "1"}, {"distance", 1}});
        cases.append(QJsonObject{{"command", "wall.opening.set"}, {"placement", "1"}, {"wall", "1"},
                                 {"side", "left"}, {"kind", "window"}, {"station", 3},
                                 {"sill", .8}, {"width", 1}, {"height", 1.2}});
        cases.append(QJsonObject{{"command", "wall.opening.detach"}, {"placement", "1"}});
        cases.append(QJsonObject{{"command", "wall.opening.delete"}, {"placement", "1"}});
        cases.append(QJsonObject{{"command", "wall.rule.fixed"}, {"wall", "1"}, {"placement", "1"},
                                 {"anchor", "end"}, {"offset", -6}});
        cases.append(QJsonObject{{"command", "wall.rule.spacing"}, {"wall", "1"},
                                 {"members", QJsonArray{"1", "2"}}, {"startMargin", 1},
                                 {"endMargin", .5}});
        cases.append(QJsonObject{{"command", "wall.rule.release"}, {"rule", "1"}});
        cases.append(QJsonObject{{"command", "assembly.room"}});
        cases.append(QJsonObject{{"command", "assembly.room.adopt_hosted"}, {"body", "3"}});
        cases.append(QJsonObject{{"command", "assembly.window.resize"},
                                 {"body", "6"},
                                 {"width", 1.4},
                                 {"scope", "instance"}});
        cases.append(QJsonObject{{"command", "reference_image.create"}, {"name", "Reference"},
                                  {"asset", "1"}, {"width", 2}, {"height", 1}});
        cases.append(QJsonObject{{"command", "reference_image.update"}, {"body", "1"}, {"opacity", .5}});
        cases.append(QJsonObject{{"command", "reference_image.calibrate"}, {"body", "1"},
                                  {"first", QJsonArray{0,0}}, {"second", QJsonArray{1,0}},
                                  {"knownLength", 4}});
        // Component parameter operations (R093.d) on a parametric definition #1.
        auto parameterCase = [&](const char *name, QJsonObject fields) {
            fields["command"] = name;
            cases.append(fields);
        };
        parameterCase("component_parameter.define",
                      {{"definition", "1"}, {"name", "height"}, {"label", "Height"},
                       {"type", "length"}, {"mode", "input"}, {"expression", "2 m"}});
        parameterCase("component_parameter.update",
                      {{"definition", "1"}, {"name", "width"}, {"expression", "3 m"}});
        parameterCase("component_parameter.rename",
                      {{"definition", "1"}, {"name", "width"}, {"newName", "span"}});
        parameterCase("component_parameter.remove", {{"definition", "1"}, {"name", "spare"}});
        parameterCase("component_parameter.drive",
                      {{"definition", "1"}, {"kind", "visibility"}, {"member", "1"},
                       {"expression", "width > 1 m"}, {"data", QJsonObject{}}});
        parameterCase("component_parameter.undrive", {{"definition", "1"}, {"driver", "1"}});
        parameterCase("component_parameter.rebind", {{"definition", "1"}, {"all", true}});
        parameterCase("component_parameter.override",
                      {{"body", "1"}, {"values", QJsonObject{{"width", "2 m"}}}});
        parameterCase("component_parameter.reset", {{"body", "1"}, {"all", true}});
        parameterCase("component_parameter.promote", {{"body", "1"}});
        // Site and terrain operations (R095.a, ADR 0168 §5).
        parameterCase("site.set", {{"easting", 512300}, {"northing", 5234500},
                                   {"elevation", 12}, {"crs", "EPSG:32633"}});
        parameterCase("site.reanchor", {{"easting", 512000}, {"northing", 5234000}});
        // R107.a (ADR 0181 §2.1): the origin's own UTM position in zone 30 (London).
        parameterCase("site.set_geographic",
                      {{"latitude", 51.5}, {"longitude", -0.1}, {"zone", 30}});
        parameterCase("site.clear_geographic", {});
        parameterCase("terrain.explode", {{"body", "1"}});
        // Terrain import (R095.c): a small point file in metres, far from the model.
        const auto terrainPoints =
            QString::fromLatin1(QByteArray("100 100 1\n110 100 2\n100 110 3\n110 110 1.5\n")
                                    .toBase64());
        parameterCase("terrain.inspect_source",
                      {{"data", terrainPoints}, {"format", "points"}, {"units", "m"}});
        parameterCase("terrain.import", {{"data", terrainPoints}, {"format", "points"},
                                         {"units", "m"}, {"crs", "EPSG:32633"}});
        // R095.c2: terrains from model edges, settings and regenerate (fixtures set below).
        parameterCase("terrain.create_from_edges", {{"edges", QJsonArray{}}});
        parameterCase("terrain.set_parameters",
                      {{"terrain", "1"}, {"boundary", "maxEdgeLength"}, {"maxEdgeLength", 5}});
        parameterCase("terrain.regenerate", {{"terrain", "1"}});
        // R096.a: the edit list commands (the fixture has one test-only edit).
        parameterCase("terrain.reset_edits", {{"terrain", "1"}});
        parameterCase("terrain.remove_edit", {{"terrain", "1"}, {"edit", 1}});
        // R096.c: source edits on the same fixture (a spot-point source over one triangle).
        parameterCase("terrain.edit_source",
                      {{"terrain", "1"},
                       {"source", 1},
                       {"points", QJsonArray{QJsonArray{0, 0, -3}, QJsonArray{2, 0, -3},
                                             QJsonArray{2, 2, -1.5}, QJsonArray{0, 2, -3}}}});
        parameterCase("terrain.add_source",
                      {{"terrain", "1"},
                       {"role", "points"},
                       {"points", QJsonArray{QJsonArray{1.5, 0.5, -2.5}}}});
        parameterCase("terrain.remove_source", {{"terrain", "1"}, {"source", 1}});
        // R096.b: a sculpt on the same fixture (a click over one corner of the triangle).
        parameterCase("terrain.sculpt", {{"terrain", "1"},
                                         {"mode", "raise"},
                                         {"path", QJsonArray{QJsonArray{2, 0}}},
                                         {"radius", 1},
                                         {"amount", 0.5}});
        // R096.d: a small pad inside the same fixture's triangle, and a change of its elevation.
        parameterCase("terrain.stamp_pad",
                      {{"terrain", "1"},
                       {"footprint",
                        QJsonObject{{"polygon", QJsonArray{QJsonArray{1.3, 0.3}, QJsonArray{1.7, 0.3},
                                                           QJsonArray{1.7, 0.7}, QJsonArray{1.3, 0.7}}}}},
                       {"elevation", -2.78},
                       {"mode", "width"},
                       {"width", 0.1}});
        parameterCase("terrain.update_edit", {{"terrain", "1"}, {"edit", 1}, {"elevation", -2.76}});
        // R096.e: a line draped across the same fixture's triangle (its edges are set below).
        parameterCase("terrain.drape", {{"terrain", "1"}, {"mode", "imprint"}, {"edges", QJsonArray{}}});
        // R095.e2: display settings (contours, interval, shading); the fixture is set below.
        parameterCase("terrain.set_display", {{"terrain", "1"},
                                              {"contours", true},
                                              {"contourInterval", 0.5},
                                              {"shading", "elevationBands"}});
        // R100.a: a packaged style (no texture) applied as one edit to the fixture document.
        {
            Document packaged;
            auto style = packaged.style();
            style.profiles = true;
            packaged.setStyle(style);
            const auto bytes = exportStyleBundle(packaged, StyleMetadata{"Packaged", {}, {}});
            cases.append(QJsonObject{{"command", "style.apply"},
                                     {"data", QString::fromLatin1(bytes.toBase64())}});
        }
        // R100.d: one textured material imported from the generated basic catalog, inline.
        cases.append(QJsonObject{
            {"command", "catalog.import"},
            {"catalog", QString::fromLatin1(catalog_fixture::basic().toBase64(
                            QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals))},
            {"entries", QJsonArray{"Oak"}}});
        check(commandCatalog().size() == cases.size(),
              "All published commands have executable cases");
        const bool wallsOnly = app.arguments().contains("--walls");
        int wallCases = 0;
        for (auto value : cases) {
            auto command = value.toObject();
            if (command["command"].toString().startsWith("wall."))
                ++wallCases;
            else if (wallsOnly)
                continue;
            auto descriptor = commandDescription(command["command"].toString());
            check(!descriptor["label"].toString().isEmpty(), "Human command label exists");
            auto schema = descriptor["parameters"].toObject();
            auto request = [&](const Document &doc, QJsonObject item) {
                QJsonArray commands{item};
                if (command["command"] == "assert.measurement" || command["command"] == "assert.clearance")
                    commands.prepend(QJsonObject{{"command", "document.units"}, {"units", "mm"}});
                return QJsonObject{{"apiVersion", 1},
                                   {"documentId", QString::fromStdString(doc.identity())},
                                   {"expectedRevision", QString::number(doc.revision())},
                                   {"commands", commands}};
            };
            Document doc = source;
            const auto name = command["command"].toString();
            if (name.startsWith("wall.") && name != "wall.create") {
                const auto wall = createWall(doc, WallPointNode{0, 0}, WallPointNode{10, 0}, .2);
                if (name == "wall.slide" || name == "wall.detach_end") {
                    const auto carrier =
                        createWall(doc, WallPointNode{0, 6}, WallPointNode{10, 6}, .2);
                    command["wall"] = QString::number(
                        createWall(doc, WallTeeNode{wall, 4}, WallTeeNode{carrier, 4}, .2));
                }
                if (name.startsWith("wall.opening.")) {
                    const auto opening = test::createWallOpeningFixture(doc);
                    command["placement"] = QString::number(opening.window);
                    if (name == "wall.opening.set")
                        command["wall"] = QString::number(wall);
                    else
                        setWallOpening(doc, opening.window,
                                       {wall, WallSide::Left, WallOpeningKind::Window, 3, .8, 1, 1.2});
                }
                if (name.startsWith("wall.rule.")) {
                    const auto opening = test::createWallOpeningFixture(doc);
                    setWallOpening(doc, opening.window,
                                   {wall, WallSide::Left, WallOpeningKind::Window, 3, .8, 1, 1.2});
                    if (name == "wall.rule.fixed") {
                        command["wall"] = QString::number(wall);
                        command["placement"] = QString::number(opening.window);
                    } else if (name == "wall.rule.spacing") {
                        setWallOpening(doc, opening.door,
                                       {wall, WallSide::Right, WallOpeningKind::Door, 7, 0, .9, 2.1});
                        command["wall"] = QString::number(wall);
                        command["members"] =
                            QJsonArray{QString::number(opening.window), QString::number(opening.door)};
                    } else {
                        setWallRule(doc, opening.window, WallFixedOffset{wall, WallRuleAnchor::Start, 0, 3});
                        command["rule"] = QString::number(opening.window);
                    }
                }
            }
            if (command["command"] == "assert.clearance") {
                doc.extrude(1, 5, 1);
                const auto other = doc.addFace({{{2, 0, 0}, {3, 0, 0}, {3, 1, 0}, {2, 1, 0}}});
                doc.extrude(other, 5, 1);
                command["bodies"] = QJsonArray{"1", QString::number(other)};
            }
            if (command["command"] == "layout.align" || command["command"] == "layout.distribute") {
                const auto moving = doc.addFace({{{2, 0, 0}, {3, 0, 0}, {3, 1, 0}, {2, 1, 0}}});
                if (command["command"] == "layout.align") {
                    command["placements"] = QJsonArray{"1", QString::number(moving)};
                } else {
                    const auto end = doc.addFace({{{8, 0, 0}, {9, 0, 0}, {9, 1, 0}, {8, 1, 0}}});
                    command["placements"] = QJsonArray{"1", QString::number(moving), QString::number(end)};
                    command["end"] = QString::number(end);
                }
            }
            if (command["command"].toString().startsWith("reference_image.")) {
                const auto asset = createAsset(doc, "Reference", "image/png");
                if (command["command"] == "reference_image.create") command["asset"] = QString::number(asset);
                else command["body"] = QString::number(createReferenceImage(doc, {asset, 2, 1, 1}));
            }
            if (command["command"] == "text.update" || command["command"] == "text.bake") {
                const auto id = doc.nextId();
                executeTextCommand(doc, {{"command", "text.create"}, {"name", "Existing text"},
                                         {"text", "O"}, {"family", "DejaVu Sans"}, {"height", .2},
                                         {"allowSubstitution", true}});
                command["body"] = QString::number(id);
            }
            if (command["command"].toString().startsWith("annotation.") &&
                command["command"] != "annotation.create") {
                AnnotationRecord annotation;
                annotation.name = "Existing";
                annotation.anchors = {pointAnchor({}), pointAnchor({1,0,0})};
                createAnnotation(doc, annotation);
            }
            if (command["command"].toString().startsWith("section.") &&
                command["command"] != "section.create")
                createSection(doc, "Existing", 0, {});
            if (command["command"].toString().startsWith("saved_scene.") &&
                command["command"] != "saved_scene.create") {
                SceneSnapshot savedStyle;
                savedStyle.style = wireframeStyle;
                createScene(doc, "First", savedStyle);
                createScene(doc, "Second", savedStyle);
            }
            if (command["command"].toString().startsWith("camera_path.")) {
                // Camera paths keyframe saved scenes with cameras.
                SceneSnapshot pathView;
                pathView.camera = SceneCamera{};
                const auto front = createScene(doc, "Front", pathView);
                pathView.camera->yaw = 90;
                const auto side = createScene(doc, "Side", pathView);
                if (command["command"] == "camera_path.create") {
                    command["keyframes"] =
                        QJsonArray{QString::number(front), QString::number(side)};
                } else {
                    executePresentationCommand(
                        doc, QJsonObject{{"command", "camera_path.create"},
                                         {"name", "Existing"},
                                         {"keyframes", QJsonArray{QString::number(front),
                                                                  QString::number(side)}},
                                         {"timing", QJsonObject{{"framesPerSecond", 24},
                                                                {"transitionSteps", 2},
                                                                {"holdSteps", 1}}}});
                    command["path"] = QString::number(doc.cameraPaths().begin()->first);
                }
            }
            if (command["command"].toString().startsWith("render_preset.") &&
                command["command"] != "render_preset.create") {
                executePresentationCommand(doc, QJsonObject{{"command", "render_preset.create"},
                                                            {"name", "Existing"},
                                                            {"width", 64},
                                                            {"height", 64},
                                                            {"samples", 1},
                                                            {"seed", 0},
                                                            {"engine", "cycles"}});
                command["preset"] = QString::number(doc.renderPresets().begin()->first);
            }
            if (command["command"].toString().startsWith("drawing_")) {
                SceneSnapshot plan;
                plan.camera = SceneCamera{};
                plan.camera->pitch = 90;
                plan.camera->orthographic = true;
                const auto scene = createScene(doc, "Plan", plan);
                if (command.contains("source"))
                    command["source"] = QJsonObject{{"kind", "scene"}, {"scene", QString::number(scene)}};
                if (command["command"] != "drawing_sheet.create") {
                    createDrawingSheet(doc, "First", {420, 297});
                    createDrawingSheet(doc, "Second", {420, 297});
                }
                if ((command["command"].toString().startsWith("drawing_view.") &&
                     command["command"] != "drawing_view.create") ||
                    command["command"] == "drawing_item.reattach") {
                    DrawingViewRecord view;
                    view.name = "Existing";
                    view.sheet = 1;
                    view.source = {DrawingViewSourceKind::Scene, scene};
                    createDrawingView(doc, view);
                }
                if (command["command"] == "drawing_item.reattach") {
                    const auto &vertices = doc.bodies().at(1)->surface.vertices;
                    const auto a = vertices.begin()->first, b = std::next(vertices.begin())->first;
                    DrawingDimensionItem dimension;
                    dimension.view = 1;
                    dimension.anchors = {vertexAnchor(doc, 1, a), vertexAnchor(doc, 1, b)};
                    createDrawingItem(doc, 1, dimension);
                    command["anchors"] = QJsonArray{
                        QJsonObject{{"kind", "vertex"}, {"body", "1"}, {"vertex", QString::number(b)}},
                        QJsonObject{{"kind", "vertex"}, {"body", "1"}, {"vertex", QString::number(a)}}};
                } else if (command["command"].toString().startsWith("drawing_item.") &&
                           command["command"] != "drawing_item.create") {
                    createDrawingItem(doc, 1, DrawingTextItem{});
                    createDrawingItem(doc, 1, DrawingTextItem{});
                }
            }
            if (command["command"].toString().startsWith("assembly.")) {
                doc = command["command"] == "assembly.site_place" ? source : Document{};
                if (command["command"] == "assembly.window.resize" ||
                    command["command"] == "assembly.room.adopt_hosted") {
                    const auto room =
                        executeBatch(doc, request(doc, {{"command", "assembly.room"}}));
                    const auto authored = room["recipeOperations"].toArray()[0].toObject();
                    command["body"] = command["command"] == "assembly.room.adopt_hosted"
                                          ? authored["room"]
                                          : authored["windows"].toArray()[0].toObject()["body"];
                }
            }
            if (command["command"].toString().startsWith("asset.") &&
                command["command"] != "asset.import" && command["command"] != "asset.missing")
                createAsset(doc, "Data", "application/octet-stream",
                            std::make_shared<AssetPayload>(std::vector<std::uint8_t>{0, 1, 2}));
            if (command["command"].toString().startsWith("material.") &&
                command["command"] != "material.create" && command["command"] != "material.color")
                createMaterial(doc, "Paint", {.7f, .2f, .3f});
            if (command["command"].toString().startsWith("tag.") &&
                command["command"] != "tag.create")
                createTag(doc, "Tag");
            if (command["command"].toString().startsWith("component.") &&
                command["command"] != "component.create" &&
                command["command"] != "component.selection" &&
                command["command"] != "component.delete_definition") {
                createComponent(doc, 1);
                if (command["command"] == "component.replace") {
                    const auto raw = doc.addFace({{{0, 0, 0}, {2, 0, 0}, {2, 1, 0}, {0, 1, 0}}});
                    createComponent(doc, raw);
                }
            }
            if (command["command"].toString().startsWith("component_parameter.")) {
                const auto component = createComponent(doc, 1);
                const auto &definition = *doc.definitions().at(component.definition);
                Id member = 0;
                for (const auto &[id, body] : definition.members)
                    if (id != definition.root && !member)
                        member = id;
                if (command.contains("member"))
                    command["member"] = QString::number(member);
                if (command.contains("body"))
                    command["body"] = QString::number(component.instance);
                ComponentParameterSpec width{"width", "Width", ParameterType::Length,
                                             ComponentParameterMode::Input, "1 m"};
                defineComponentParameter(doc, component.definition, width);
                ComponentParameterSpec spare{"spare", "Spare", ParameterType::Number,
                                             ComponentParameterMode::Input, "1"};
                defineComponentParameter(doc, component.definition, spare);
                ComponentDriverSpec visible;
                visible.kind = ComponentDriverKind::Visibility;
                visible.member = member;
                visible.expression = "width > 0 m";
                driveComponent(doc, component.definition, 0, visible);
                if (command["command"] == "component_parameter.rebind")
                    editComponentDefinition(doc, component.definition, [&](Document &draft) {
                        draft.move(member, {0, 0, .01});
                        return ChangeReport{};
                    });
                if (command["command"] == "component_parameter.reset" ||
                    command["command"] == "component_parameter.promote")
                    overrideComponentParameters(
                        doc, component.instance,
                        {{"width", ParameterQuantity{2, parameterDimension(ParameterType::Length)}}});
            }
            if (command["command"] == "component.glue" ||
                command["command"] == "component.attach" ||
                command["command"] == "component.bind" ||
                command["command"] == "component.detach" ||
                command["command"] == "component.bake_host") {
                const auto &definition = *doc.definitions().at(1);
                Id member = 0, face = 0;
                for (const auto &[id, body] : definition.members)
                    if (!body->surface.faces.empty()) {
                        member = id;
                        face = body->surface.faces.begin()->first;
                        break;
                    }
                setComponentGlue(doc, 1, ComponentGlue{member, face, {}, {1, 0, 0}, false});
                const auto host = doc.addFace({{{-5, -5, 0}, {5, -5, 0}, {5, 5, 0}, {-5, 5, 0}}});
                const auto hostFace = doc.bodies().at(host)->surface.faces.begin()->first;
                if (command.contains("host")) {
                    command["host"] = QString::number(host);
                    command["face"] = QString::number(hostFace);
                }
                if (command["command"] == "component.detach" ||
                    command["command"] == "component.bake_host")
                    bindComponentAtCurrentPose(doc, 1, host, hostFace, 0);
                if (command["command"] == "component.bake_host")
                    command["body"] = QString::number(host);
            }
            if (command["command"] == "geometry.orient_faces") {
                doc.extrude(1, 5, 1);
                reverseSelectedFaces(
                    doc,
                    {{1, SelectionKind::Face, doc.bodies().at(1)->surface.faces.rbegin()->first}},
                    0);
            }
            if (command["command"] == "geometry.boolean" || command["command"] == "geometry.trim" ||
                command["command"] == "geometry.split" ||
                command["command"] == "geometry.outer_shell") {
                doc.extrude(1, 5, 1);
                const auto other =
                    doc.addFace({{{.5, 0, 0}, {1.5, 0, 0}, {1.5, 1, 0}, {.5, 1, 0}}});
                doc.extrude(other, 5, 1);
            }
            if (command["command"] == "geometry.intersect")
                doc.addFace({{{.5, 0, -1}, {.5, 1, -1}, {.5, 1, 1}, {.5, 0, 1}}});
            if (command["command"] == "site.reanchor")
                setSiteOrigin(doc, SiteOrigin{512300, 5234500, 0, {}, {}});
            if (command["command"] == "site.set_geographic" ||
                command["command"] == "site.clear_geographic") {
                const auto grid = geoToUtm({51.5, -0.1}, 30);
                setSiteOrigin(doc, SiteOrigin{grid.easting, grid.northing, 0, {}, {}});
            }
            if (command["command"] == "site.clear_geographic") {
                const GeoPosition london{51.5, -0.1};
                setSiteGeographic(doc, SiteGeographic{51.5,
                                                      -0.1,
                                                      "WGS84",
                                                      30,
                                                      true,
                                                      utmGridConvergence(london, 30),
                                                      "unknown",
                                                      {"typed", "", ""}});
            }
            if (command["command"] == "terrain.explode" ||
                command["command"] == "terrain.set_display") {
                TerrainMesh mesh{{{0, 0, -3}, {2, 0, -3}, {2, 2, -2}, {0, 2, -3}},
                                 {{0, 1, 2}, {0, 2, 3}}};
                TerrainRecord record;
                record.generator = "test/terrain-v1";
                const auto terrain = QString::number(createTerrain(doc, mesh, record).terrain);
                command[command["command"] == "terrain.explode" ? "body" : "terrain"] = terrain;
            }
            if (command["command"] == "terrain.set_parameters" ||
                command["command"] == "terrain.regenerate" ||
                command["command"] == "terrain.reset_edits" ||
                command["command"] == "terrain.remove_edit" ||
                command["command"] == "terrain.edit_source" ||
                command["command"] == "terrain.add_source" ||
                command["command"] == "terrain.remove_source" ||
                command["command"] == "terrain.sculpt" ||
                command["command"] == "terrain.stamp_pad" ||
                command["command"] == "terrain.update_edit" ||
                command["command"] == "terrain.drape") {
                // Stored points whose mesh is not the hand-made one, so both commit.
                TerrainMesh mesh{{{0, 0, -3}, {2, 0, -3}, {2, 2, -2}}, {{0, 1, 2}}};
                TerrainRecord record;
                record.generator = "test/terrain-v1";
                record.parameters.boundary = TerrainBoundaryMode::ConvexHull;
                record.sources = {{TerrainSourceRole::Points,
                                   "points, code (none)",
                                   {{0, 0, -3}, {2, 0, -3}, {2, 2, -2}, {0, 2, -3}}}};
                const auto terrain = createTerrain(doc, mesh, record);
                command["terrain"] = QString::number(terrain.terrain);
                if (command["command"] == "terrain.update_edit") {
                    QJsonObject pad = command;
                    pad["command"] = "terrain.stamp_pad";
                    pad.remove("edit");
                    pad["footprint"] = QJsonObject{
                        {"polygon", QJsonArray{QJsonArray{1.3, 0.3}, QJsonArray{1.7, 0.3},
                                               QJsonArray{1.7, 0.7}, QJsonArray{1.3, 0.7}}}};
                    pad["elevation"] = -2.78;
                    pad["mode"] = "width";
                    pad["width"] = 0.1;
                    executeTerrainCommand(doc, pad);
                }
                if (command["command"] == "terrain.drape") {
                    const auto wires = doc.addWire(0, {0.6, 0.3, 5}, {1.8, 1.0, 5});
                    QJsonArray edges;
                    for (const auto &[edge, record] : doc.bodies().at(wires)->topology.edges)
                        edges.append(QJsonObject{{"body", QString::number(wires)},
                                                 {"edge", QString::number(edge)}});
                    command["edges"] = edges;
                }
                if (command["command"] == "terrain.reset_edits" ||
                    command["command"] == "terrain.remove_edit") {
                    terrain_test_kinds::registerKinds();
                    applyTerrainEdit(doc, terrain.terrain, "test.lift",
                                     terrain_test_kinds::lift(
                                         doc.bodies().at(terrain.tiles.front())->tileKey, .5),
                                     "Lift");
                }
            }
            if (command["command"] == "terrain.create_from_edges") {
                // A three-edge breakline drawn as wires.
                const auto wires = doc.addWire(0, {10, 10, 0}, {12, 10, 1});
                doc.addWire(wires, {12, 10, 1}, {12, 12, 2});
                doc.addWire(wires, {12, 12, 2}, {10, 13, 1});
                QJsonArray edges;
                for (const auto &[edge, record] : doc.bodies().at(wires)->topology.edges)
                    edges.append(QJsonObject{{"body", QString::number(wires)},
                                             {"edge", QString::number(edge)}});
                command["edges"] = edges;
            }
            if (command["command"] == "geometry.merge_context")
                doc.addFace({{{1, 0, 0}, {2, 0, 0}, {2, 1, 0}, {1, 1, 0}}});
            if (command["command"] == "group.explode" || command["command"] == "scene.reparent")
                createGroup(doc, {1});
            if (command["command"] == "guide.offset" || command["command"] == "guide.erase" ||
                command["command"] == "guide.clear")
                doc.addGuide(1, guideLine({}, {1, 0, 0}));
            if (command["command"] == "geometry.heal_face")
                doc.eraseFace(1, 5);
            if (command["command"] == "geometry.cleanup") {
                auto before = doc.bodies().at(1);
                auto body = std::make_shared<Body>(*before);
                const auto duplicate = body->surface.nextId++;
                body->surface.vertices[duplicate] = body->surface.vertices.begin()->second;
                doc.apply({"Duplicate fixture", {{1, before, body}}}, doc.revision());
            }
            // R111: an unplaced definition to delete (its placement is erased; the definition stays).
            if (command["command"] == "component.delete_definition") {
                const auto component = createComponent(doc, 1);
                executeBatch(doc, request(doc, {{"command", "geometry.erase_selection"},
                                                {"entities", QJsonArray{QJsonObject{
                                                                 {"body", QString::number(component.instance)},
                                                                 {"kind", "context"},
                                                                 {"entity", "0"}}}}}));
                command["definition"] = QString::number(component.definition);
            }
            // R111: a purge needs one unused record to remove.
            if (command["command"] == "document.purge_unused")
                createMaterial(doc, "Unused", {.2f, .2f, .2f});
            const auto baseline = doc;
            const auto original = encodeDocument(doc);
            for (auto key : schema["required"].toArray()) {
                auto missing = command;
                missing.remove(key.toString());
                rejects([&] { executeBatch(doc, request(doc, missing)); });
                check(encodeDocument(doc) == original, "Missing field never mutates document");
            }
            auto unknown = command;
            unknown["unrecognized"] = true;
            rejects([&] { executeBatch(doc, request(doc, unknown)); });
            check(encodeDocument(doc) == original, "Unknown field never mutates document");
            const auto revision = doc.revision();
            const auto response = executeBatch(doc, request(doc, command));
            if (command["command"] == "component.delete_definition") {
                const auto definition = command["definition"].toString().toULongLong();
                check(doc.revision() == revision + 1 && !doc.definitions().contains(definition),
                      "Deleting an unused definition commits once and removes it");
                doc.undo();
                check(doc.definitions().contains(definition),
                      "Undo restores the deleted definition");
                continue;
            }
            if (command["command"] == "terrain.inspect_source") {
                check(response["status"] == "inspected" && doc.revision() == revision &&
                          encodeDocument(doc) == original,
                      "terrain.inspect_source changes nothing");
                continue;
            }
            if (command["command"] == "group.selection") {
                const auto transfer = response["transfers"].toArray()[0].toObject();
                check(response["copies"].toArray().empty() && transfer["sourceBody"] == "1" &&
                          transfer["faces"].toObject()["5"] == "5",
                      "Grouping returns typed transfers separately from copies");
            }
            check(doc.revision() == revision + 1, "Registered command commits once");
            doc.undo();
            if (baseline.bodies().empty()) {
                check(doc.bodies().empty(), "Room creation undo restores an empty model");
            } else {
                auto expectedBody = *baseline.bodies().at(1);
                check(doc.bodies().at(1)->surface.nextId >= expectedBody.surface.nextId,
                      "Undo retains surface allocator high-water mark");
                expectedBody.surface.nextId = doc.bodies().at(1)->surface.nextId;
                expectedBody.topology.nextId = doc.bodies().at(1)->topology.nextId;
                check(doc.bodies().size() == baseline.bodies().size() &&
                          *doc.bodies().at(1) == expectedBody,
                      "Registered command undo restores source geometry and metadata");
            }
            if (name.startsWith("wall.")) {
                auto graph = baseline.wallGraph();
                if (graph)
                    graph->nextNodeId = doc.nextWallNodeId();
                check(graph == doc.wallGraph() && doc.nextWallNodeId() >= baseline.nextWallNodeId(),
                      "Wall command undo restores the graph and retains the node allocator floor");
            }
            check(doc.hostedComponents() == baseline.hostedComponents(),
                  "Registered command undo restores attachment records");
            check(doc.tags() == baseline.tags(), "Registered command undo restores tag records");
            check(doc.materials() == baseline.materials(),
                  "Registered command undo restores material records");
            check(doc.assets() == baseline.assets(),
                  "Registered command undo restores asset records");
        }
        if (wallsOnly) {
            check(wallCases == 10, "Exercise all wall commands");
            return 0;
        }
        Document groupedBatch = source;
        Document taggedMerge;
        const auto redTag = createTag(taggedMerge, "Red");
        const auto blueTag = createTag(taggedMerge, "Blue");
        for (unsigned i = 0; i < 4; ++i) {
            const auto body = taggedMerge.addFace({{{double(i), 0, 0},
                                                    {double(i + 1), 0, 0},
                                                    {double(i + 1), 1, 0},
                                                    {double(i), 1, 0}}});
            assignTag(taggedMerge, body, i < 2 ? redTag : blueTag);
        }
        const auto taggedBefore = encodeDocument(taggedMerge);
        const auto tagQuery = executeQuery(taggedMerge, {{"query", "tags.describe"}});
        check(tagQuery["tags"].toArray().size() == 2 && encodeDocument(taggedMerge) == taggedBefore,
              "Tag inspection is read only");
        auto tagBatch = [&](QJsonArray commands) {
            return QJsonObject{{"apiVersion", 1},
                               {"documentId", QString::fromStdString(taggedMerge.identity())},
                               {"expectedRevision", QString::number(taggedMerge.revision())},
                               {"commands", commands}};
        };
        rejects([&] {
            executeBatch(
                taggedMerge,
                tagBatch({QJsonObject{{"command", "tag.edit"}, {"tag", "1"}, {"name", "Changed"}},
                          QJsonObject{{"command", "tag.assign"}, {"body", "1"}, {"tag", "999"}}}));
        });
        check(encodeDocument(taggedMerge) == taggedBefore,
              "Failed tag batch rolls back metadata and assignments together");
        const auto mergedTags = executeBatch(
            taggedMerge,
            tagBatch({QJsonObject{{"command", "geometry.merge_context"}, {"context", "0"}}}));
        check(taggedMerge.bodies().size() == 2 && taggedMerge.bodies().at(1)->tag == redTag &&
                  taggedMerge.bodies().at(3)->tag == blueTag &&
                  mergedTags["transfers"].toArray().size() == 4,
              "Public merge welds matching tag partitions while preserving separate tag ownership");
        taggedMerge.undo();
        check(taggedMerge.bodies().size() == 4, "Partitioned tagged merge remains one undo");
        const auto beforeTagVisibility = taggedMerge.bodies();
        executeBatch(
            taggedMerge,
            tagBatch({QJsonObject{{"command", "tag.edit"}, {"tag", "1"}, {"visible", false}}}));
        check(taggedMerge.bodies() == beforeTagVisibility &&
                  executeQuery(taggedMerge, {{"query", "document.describe"}})["bodies"]
                      .toArray()[0]
                      .toObject()["effectiveHidden"]
                      .toBool(),
              "Public visibility metadata changes presentation without replacing geometry records");
        executeBatch(
            groupedBatch,
            {{"apiVersion", 1},
             {"documentId", QString::fromStdString(groupedBatch.identity())},
             {"expectedRevision", QString::number(groupedBatch.revision())},
             {"commands",
              QJsonArray{
                  QJsonObject{{"command", "group.create"}, {"members", QJsonArray{"1"}}},
                  QJsonObject{{"command", "scene.state"}, {"body", "2"}, {"locked", true}}}}});
        check(groupedBatch.bodies().at(2)->locked && groupedBatch.bodies().at(1)->parent == 2,
              "One batch can create and then lock a new assembly");
        const auto lockedBytes = encodeDocument(groupedBatch);
        rejects([&] {
            executeBatch(groupedBatch,
                         {{"apiVersion", 1},
                          {"documentId", QString::fromStdString(groupedBatch.identity())},
                          {"expectedRevision", QString::number(groupedBatch.revision())},
                          {"commands", QJsonArray{QJsonObject{{"command", "scene.state"},
                                                              {"body", "2"},
                                                              {"locked", false}},
                                                  QJsonObject{{"command", "geometry.translate"},
                                                              {"body", "1"},
                                                              {"delta", QJsonArray{1, 0, 0}}}}}});
        });
        check(encodeDocument(groupedBatch) == lockedBytes,
              "Unlock-and-edit batch cannot bypass an original ancestor lock");
        for (const auto &invalid :
             {QJsonObject{{"command", "scene.state"}, {"body", "1"}, {"hidden", 1}},
              QJsonObject{{"command", "scene.state"}, {"body", "1"}},
              QJsonObject{{"command", "group.create"}, {"members", QJsonArray{"1", "1"}}}})
            rejects([&] {
                executeBatch(groupedBatch,
                             {{"apiVersion", 1},
                              {"documentId", QString::fromStdString(groupedBatch.identity())},
                              {"expectedRevision", QString::number(groupedBatch.revision())},
                              {"commands", QJsonArray{invalid}}});
            });
        Document subdivided = source;
        const auto originalBody = *subdivided.bodies().at(1);
        auto insertion = [](QJsonArray first, QJsonArray last) {
            return QJsonObject{{"command", "geometry.insert_edges"},
                               {"body", "1"},
                               {"origin", QJsonArray{0, 0, 0}},
                               {"normal", QJsonArray{0, 0, 1}},
                               {"edges", QJsonArray{QJsonArray{first, last}}}};
        };
        auto request = [&](QJsonArray commands) {
            return QJsonObject{{"apiVersion", 1},
                               {"documentId", QString::fromStdString(subdivided.identity())},
                               {"expectedRevision", QString::number(subdivided.revision())},
                               {"commands", commands}};
        };
        const auto initialRevision = subdivided.revision();
        auto outcome = executeBatch(subdivided, request({insertion({0, .5, 0}, {1, .5, 0}),
                                                         insertion({.5, 0, 0}, {.5, 1, 0})}));
        check(subdivided.revision() == initialRevision + 1 &&
                  subdivided.bodies().at(1)->surface.faces.size() == 4,
              "Two staged arrangements commit once");
        const auto mappings = outcome["changes"]
                                  .toObject()["1"]
                                  .toObject()["faces"]
                                  .toObject()["descendants"]
                                  .toObject();
        check(mappings["5"].toArray().size() == 4,
              "Face lineage composes through a multi-operation batch");
        const auto encoded = encodeContainer(subdivided);
        const auto reopened = decodeContainer(encoded);
        check(*reopened.bodies().at(1) == *subdivided.bodies().at(1),
              "Arrangement persists exact topology");
        subdivided.undo();
        check(subdivided.bodies().at(1)->surface.faces == originalBody.surface.faces &&
                  subdivided.bodies().at(1)->topology.edges == originalBody.topology.edges,
              "Arrangement batch undo restores original connectivity");
        subdivided.redo();
        check(subdivided.bodies().at(1)->surface == reopened.bodies().at(1)->surface,
              "Arrangement batch redo restores result");
        const auto beforeFailure = encodeDocument(subdivided);
        rejects([&] {
            executeBatch(subdivided, request({insertion({0, .25, 0}, {1, .25, 0}),
                                              insertion({0, 0, 0}, {1, 1, .1})}));
        });
        check(encodeDocument(subdivided) == beforeFailure,
              "Invalid later insertion rolls back the whole batch");
        Document seam;
        auto body = std::make_shared<Body>();
        body->id = 1;
        body->surface.addFace({{{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}}});
        const auto adjacent = body->surface.addFace({{{2, 0, 0}, {4, 0, 0}, {4, 2, 0}, {2, 2, 0}}});
        std::set<Id> duplicated;
        for (auto &vertex : body->surface.faces.at(adjacent).loops[0])
            if (body->surface.vertices.at(vertex).x == 2) {
                const auto copy = body->surface.nextId++;
                body->surface.vertices[copy] = body->surface.vertices.at(vertex);
                duplicated.insert(copy);
                vertex = copy;
            }
        seam.apply({"Seam fixture", {{1, nullptr, body}}}, seam.revision());
        auto seamBefore = seam.bodies().at(1);
        Id keptEdge = 0, duplicateEdge = 0;
        for (const auto &[id, edge] : seamBefore->topology.edges)
            if (seamBefore->surface.vertices.at(edge.a).x == 2 &&
                seamBefore->surface.vertices.at(edge.b).x == 2) {
                if (duplicated.contains(edge.a))
                    duplicateEdge = id;
                else
                    keptEdge = id;
            }
        check(keptEdge && duplicateEdge, "Seam edge fixture");
        const auto seamResult = executeBatch(
            seam,
            {{"apiVersion", 1},
             {"documentId", QString::fromStdString(seam.identity())},
             {"expectedRevision", QString::number(seam.revision())},
             {"commands", QJsonArray{QJsonObject{{"command", "geometry.cleanup"}, {"body", "1"}},
                                     QJsonObject{{"command", "geometry.split_edge"},
                                                 {"body", "1"},
                                                 {"edge", QString::number(keptEdge)},
                                                 {"fraction", .5}}}}});
        const auto descendants = seamResult["changes"]
                                     .toObject()["1"]
                                     .toObject()["edges"]
                                     .toObject()["descendants"]
                                     .toObject();
        check(descendants[QString::number(duplicateEdge)].toArray().size() == 2 &&
                  descendants[QString::number(duplicateEdge)] ==
                      descendants[QString::number(keptEdge)],
              "Cleanup-to-retained-edge lineage composes with subsequent split");
        const auto persisted = decodeContainer(encodeContainer(seam));
        check(*persisted.bodies().at(1) == *seam.bodies().at(1),
              "Cleanup/split batch persists exact merged topology");
        seam.undo();
        check(seam.bodies().at(1)->topology.edges == seamBefore->topology.edges &&
                  seam.bodies().at(1)->surface.vertices == seamBefore->surface.vertices,
              "Cleanup/split batch is one reversible operation");
        Document color = source;
        rejects([&] {
            executeBatch(
                color,
                {{"apiVersion", 1},
                 {"documentId", QString::fromStdString(color.identity())},
                 {"expectedRevision", QString::number(color.revision())},
                 {"commands", QJsonArray{QJsonObject{{"command", "material.color"},
                                                     {"body", "1"},
                                                     {"color", QJsonArray{1.00000001, 0, 0}}}}}});
        });
        check(color.revision() == source.revision(),
              "Out-of-range double color cannot round into range");
        {
            const auto expected = commandDescription("geometry.face");
            auto description = expected;
            auto parameters = description["parameters"].toObject();
            parameters["additionalProperties"] = true;
            parameters.remove("required");
            description["parameters"] = parameters;
            description["label"] = "Caller-owned replacement";
            check(commandDescription("geometry.face") == expected,
                  "Caller mutation cannot change cached authoritative schema");
            for (const auto &entry : commandCatalog()) {
                const auto original = entry.toObject();
                check(commandDescription(original["name"].toString()) == original,
                      "Cached descriptions preserve every advertised command schema");
            }
        }
        rejects([] { commandDescription("internal.commit"); });
        orphanedDefinitionCommands();
        deleteGroupCommand();
        missingReferenceCommands();
        std::cout << "Command catalog, required/unknown fields, handlers, single-step undo and "
                     "color bounds passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
