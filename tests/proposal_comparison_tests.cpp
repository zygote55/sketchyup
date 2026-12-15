#include "automation/commands.hpp"
#include "automation/inspection.hpp"
#include "automation/proposal_comparison.hpp"
#include "core/components.hpp"
#include "core/groups.hpp"
#include "core/sections.hpp"
#include "core/tags.hpp"
#include "io/preview_projection.hpp"

#include <QCoreApplication>
#include <cmath>
#include <iostream>
#include <numbers>

using namespace sketchy;

namespace {
void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}

void near(QJsonValue value, double expected, const char *message) {
    check(value.isDouble() && std::abs(value.toDouble() - expected) < 1e-6, message);
}

template <class F> void rejects(const char *code, F call) {
    try {
        call();
    } catch (const InspectionError &error) {
        check(error.code() == code, error.what());
        return;
    }
    throw std::runtime_error(std::string("Expected ") + code);
}

QJsonObject row(const QJsonArray &rows, const char *kind, QJsonValue id) {
    for (const auto &item : rows) {
        const auto record = item.toObject();
        if (record.value("kind") == QString::fromLatin1(kind) && record.value("id") == id)
            return record;
    }
    throw std::runtime_error(std::string("Missing comparison row: ") + kind);
}

QJsonObject dimensions(const QJsonObject &row, const char *side) {
    return row.value(QString::fromLatin1(side)).toObject().value("dimensions").toObject();
}

QJsonObject recipe(Document &doc, const QJsonObject &command) {
    const auto reply =
        executeBatch(doc, {{"apiVersion", 1}, {"documentId", QString::fromStdString(doc.identity())},
                           {"expectedRevision", QString::number(doc.revision())},
                           {"commands", QJsonArray{command}}});
    return reply.value("recipeOperations").toArray().at(0).toObject();
}

void roomReview(bool hosted) {
    Document doc;
    const auto room = recipe(doc, {{"command", "assembly.room"}});
    const auto roomId = room.value("room").toString();
    const auto windows = room.value("windows").toArray();
    const auto first = windows.at(0).toObject().value("body").toString();
    const auto second = windows.at(1).toObject().value("body").toString();
    const auto wall = room.value("wall").toString();
    if (hosted)
        recipe(doc, {{"command", "assembly.room.adopt_hosted"}, {"body", roomId}});

    doc.transform(roomId.toULongLong(),
                  Transform::translation({10, 30, 0}) *
                      Transform::rotation({0, 0, 1}, std::numbers::pi / 2));
    const auto folder = createTag(doc, "Hidden room", 0, true);
    const auto tag = createTag(doc, "Rooms", folder);
    assignTag(doc, roomId.toULongLong(), tag);
    editTag(doc, folder, {}, {}, false);
    const auto before = doc.readSnapshot();
    const auto stamp = doc.saveStamp();
    const auto history = doc.history().total;
    const auto oldDefinition = QString::number(doc.instances().at(first.toULongLong())->definition);
    const auto prepared = doc.prepareEdit([&](Document &draft) {
        recipe(draft, {{"command", "assembly.window.resize"}, {"body", first},
                       {"scope", "instance"}, {"width", 1.4}});
    });
    const auto &after = prepared.snapshot();
    const auto newDefinition = QString::number(after.instances().at(first.toULongLong())->definition);
    const auto afterStamp = after.saveStamp();

    const auto whole = compareProposal(before, after);
    check(whole.value("beforeRevision") == QString::number(before.revision()) &&
              whole.value("afterRevision") == QString::number(after.revision()),
          "Comparison identifies both source revisions");
    QJsonArray rows;
    const auto total = whole.value("total").toInt();
    int offset = 0;
    while (offset < total) {
        const auto page = compareProposal(before, after, offset, 2);
        check(page.value("offset") == offset && page.value("total") == total,
              "Pagination keeps a stable count and offset");
        const auto records = page.value("changes").toArray();
        check(!records.isEmpty() && records.size() <= 2, "Page size is bounded");
        for (const auto &record : records)
            rows.append(record);
        offset += int(records.size());
        check(offset < total ? page.value("nextOffset") == offset : !page.contains("nextOffset"),
              "Continuation advances and ends at the total");
    }
    check(rows == whole.value("changes").toArray(), "Small pages yield the same rows in order");

    const auto opening = row(rows, "opening", first);
    check(opening.value("change") == "updated" && opening.value("scope") == "host",
          "The selected opening carries an explicit change and scope");
    const auto openingBefore = opening.value("before").toObject();
    check(openingBefore.value("hostId") == wall && openingBefore.value("role") == "opening" &&
              openingBefore.value("hidden") == true && openingBefore.value("hostHidden") == true &&
              openingBefore.value("explicitlyHidden") == false &&
              openingBefore.value("warnings").toArray().contains("hidden_geometry"),
          "Inherited visibility and host identity remain available in a numerical review");
    near(dimensions(opening, "before").value("width"), 1.2, "Opening's before width is measured");
    near(dimensions(opening, "after").value("width"), 1.4, "Opening's after width is measured");
    near(dimensions(opening, "after").value("height"), 1.0, "Opening's height is measured");
    near(dimensions(opening, "after").value("world").toArray().at(1), 1.4,
         "Opening's world bounds reflect the rotated room");

    const auto instance = row(rows, "instance", first);
    const auto oldPlacement = instance.value("before").toObject();
    const auto newPlacement = instance.value("after").toObject();
    check(oldPlacement.value("definitionId") == oldDefinition &&
              newPlacement.value("definitionId") == newDefinition &&
              newPlacement.value("uniqueDefinition") == true &&
              newPlacement.value("role") == "window" &&
              !newPlacement.value("name").toString().isEmpty(),
          "The resized window names its instance and unique definition");
    near(dimensions(instance, "before").value("local").toArray().at(0), 1.2,
         "Instance uses measured local bounds before resize");
    near(dimensions(instance, "after").value("local").toArray().at(0), 1.4,
         "Instance uses measured local bounds after resize");

    const auto definition = row(rows, "definition", newDefinition);
    check(definition.value("change") == "created" && definition.value("before").isNull() &&
              definition.value("after").toObject().value("previousDefinitionId") == oldDefinition,
          "New definition records identify their source binding");
    near(dimensions(definition, "after").value("local").toArray().at(0), 1.4,
         "Canonical definition dimensions are measured");
    const auto sibling = row(rows, "instance", second);
    const auto siblingOpening = row(rows, "opening", second);
    check(sibling.value("change") == "unchanged" &&
              sibling.value("after").toObject().value("definitionId") == oldDefinition &&
              sibling.value("before") == sibling.value("after") &&
              siblingOpening.value("change") == "unchanged",
          "The unaffected sibling and opening retain their previous definition and geometry");
    near(dimensions(siblingOpening, "after").value("width"), 1.2, "Sibling opening stays unchanged");
    check(doc.isCurrentSnapshot(stamp) && doc.history().total == history &&
              after.isCurrentSnapshot(afterStamp) && doc.canApply(prepared),
          "Review leaves both snapshots and the prepared edit intact");
    rejects("INVALID_REQUEST", [&] { compareProposal(before, after, total + 1); });
    rejects("INVALID_REQUEST", [&] { compareProposal(before, after, 0, 101); });
    check(compareProposal(before, before).value("total") == 0, "Identical snapshots have no changes");
}

void nestedDefinitionReview() {
    Document doc;
    const auto face = doc.addFace({{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}});
    const auto leaf = createComponent(doc, face, "Leaf");
    const auto middle = createComponent(doc, createGroup(doc, {leaf.instance}), "Middle");
    const auto outer = createComponent(doc, createGroup(doc, {middle.instance}), "Outer");
    const auto unrelatedFace = doc.addFace({{{3, 0, 0}, {4, 0, 0}, {3, 1, 0}}});
    createComponent(doc, unrelatedFace, "Unrelated");

    const auto before = doc.readSnapshot();
    const auto member = leaf.movedGeometry.at(face);
    editComponentDefinition(doc, leaf.definition, [&](Document &draft) {
        draft.transform(member, Transform::scaling({2, 1, 1}),
                        draft.bodies().at(member)->parent);
        return ChangeReport{};
    });
    for (const auto id : {middle.definition, outer.definition})
        check(before.definitions().at(id) == doc.definitions().at(id),
              "Editing the leaf preserves the enclosing canonical records");

    const auto changes = compareProposal(before, doc).value("changes").toArray();
    int definitionCount = 0;
    for (const auto &change : changes)
        if (change.toObject().value("kind") == "definition")
            ++definitionCount;
    check(definitionCount == 3, "Definition changes reach all transitive dependents");
    for (const auto id : {leaf.definition, middle.definition, outer.definition}) {
        const auto definition = row(changes, "definition", QString::number(id));
        check(definition.value("change") == "updated", "Affected definitions are updated");
        near(dimensions(definition, "before").value("local").toArray().at(0), 1,
             "The original definition width includes nested geometry");
        near(dimensions(definition, "after").value("local").toArray().at(0), 2,
             "The updated definition width includes nested geometry");
    }
}

void unavailableMeasurement(const QJsonObject &record, const char *warning) {
    const auto after = record.value("after").toObject();
    check(!after.contains("dimensions") && after.value("warnings").toArray().contains(warning),
          "An ill-conditioned transform reports unavailable dimensions");
}

void illConditionedBodyReview() {
    Document doc;
    const auto leaf = doc.addFace({{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}});
    const auto parent = createGroup(doc, {leaf});
    const auto small = Transform::scaling({1e-7, 1, 1});
    doc.transform(leaf, small, parent);
    const auto before = doc.readSnapshot();
    doc.transform(parent, small);

    const auto changes = compareProposal(before, doc).value("changes").toArray();
    const auto body = row(changes, "body", QString::number(leaf));
    near(dimensions(body, "before").value("local").toArray().at(0), 1,
         "Body dimensions are available before its world transform becomes ill-conditioned");
    unavailableMeasurement(body, "measurement_unavailable");
}

void illConditionedOpeningReview() {
    Document doc;
    const auto room = recipe(doc, {{"command", "assembly.room"}});
    const auto roomId = room.value("room").toString().toULongLong();
    const auto wall = room.value("wall").toString().toULongLong();
    const auto window = room.value("windows").toArray().at(0).toObject().value("body");
    const auto parent = createGroup(doc, {roomId});
    const auto small = Transform::scaling({1e-4, 1, 1});
    doc.transform(roomId, small, parent);
    const auto before = doc.readSnapshot();

    auto scaledRoom = before.readSnapshot();
    scaledRoom.transform(parent, small);
    const auto scaledChanges = compareProposal(before, scaledRoom).value("changes").toArray();
    const auto scaledOpening = row(scaledChanges, "opening", window);
    near(dimensions(scaledOpening, "before").value("width"), 1.2e-4,
         "Opening dimensions are available before its world axis becomes too short");
    check(scaledOpening.value("after").toObject().contains("faceId"),
          "The baked opening profile is still available in the host frame");
    unavailableMeasurement(scaledOpening, "opening_geometry_unavailable");

    auto scaledWall = before.readSnapshot();
    scaledWall.transform(wall, Transform::scaling({1e-13, 1, 1}), roomId);
    const auto wallChanges = compareProposal(before, scaledWall).value("changes").toArray();
    const auto wallOpening = row(wallChanges, "opening", window);
    check(wallOpening.value("after").toObject().value("hostId") == QString::number(wall),
          "The baked opening retains its host identity when its profile is unavailable");
    unavailableMeasurement(wallOpening, "opening_geometry_unavailable");
}

void pairedMetadata() {
    Document live;
    const auto id = live.addFace({{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}});
    auto draft = live.readSnapshot();
    draft.move(id, {1, 0, 0});
    const QJsonObject request{{"projection", "plan"}, {"width", 320}, {"height", 200}};
    const auto before = QJsonObject{{"documentId", QString::fromStdString(live.identity())},
                                    {"revision", QString::number(live.revision())},
                                    {"view", preparePreview(live, request).view}};
    const auto after = QJsonObject{{"documentId", QString::fromStdString(draft.identity())},
                                   {"revision", QString::number(draft.revision())},
                                   {"view", preparePreview(draft, request).view},
                                   {"draftHandle", "draft_1"}, {"stageVersion", 2}};
    const auto pair = [&](const QJsonObject &a, const QJsonObject &b) {
        return verifyProposalViews(live, draft, "draft_1", 2, a, b);
    };
    check(pair(before, after).value("status") == "matched",
          "Matching paired view metadata can be verified without rasterization");
    auto withCredits = after;
    auto creditedView = after.value("view").toObject();
    creditedView["sourceCredits"] = QJsonArray{"source attribution"};
    withCredits["view"] = creditedView;
    check(pair(before, withCredits).value("status") == "matched",
          "Attribution can differ while the camera stays fixed");

    auto bad = after;
    bad["revision"] = before.value("revision");
    rejects("STALE_SOURCE", [&] { pair(before, bad); });
    bad = after;
    bad["stageVersion"] = 1;
    rejects("STALE_SOURCE", [&] { pair(before, bad); });
    bad = after;
    bad["draftHandle"] = "draft_2";
    rejects("STALE_SOURCE", [&] { pair(before, bad); });
    bad = after;
    bad["documentId"] = "another-model";
    rejects("STALE_SOURCE", [&] { pair(before, bad); });
    rejects("STALE_SOURCE", [&] { pair(after, before); });
    bad = after;
    bad["view"] = QJsonObject{};
    rejects("INVALID_REQUEST", [&] { pair(before, bad); });
    for (const QJsonObject &change : {QJsonObject{{"center", QJsonArray{1, 0, 0}}},
                                      QJsonObject{{"projection", "front"}},
                                      QJsonObject{{"width", 321}},
                                      QJsonObject{{"pixelsPerMetre", 16}}}) {
        auto other = request;
        for (auto item = change.begin(); item != change.end(); ++item)
            other[item.key()] = item.value();
        bad = after;
        bad["view"] = preparePreview(draft, other).view;
        rejects("VIEW_MISMATCH", [&] { pair(before, bad); });
    }
    const auto cut = createSection(draft, "Cut", 0, {{1, 0, 0}, 0});
    setActiveSection(draft, 0, cut);
    bad = after;
    bad["revision"] = QString::number(draft.revision());
    bad["view"] = preparePreview(draft, request).view;
    rejects("VIEW_MISMATCH", [&] { pair(before, bad); });
    rejects("WRONG_DOCUMENT", [&] { compareProposal(live, Document{}); });
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        roomReview(false);
        roomReview(true);
        nestedDefinitionReview();
        illConditionedBodyReview();
        illConditionedOpeningReview();
        pairedMetadata();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
