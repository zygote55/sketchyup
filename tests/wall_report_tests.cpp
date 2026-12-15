#include "automation/inspection.hpp"
#include "automation/report_commands.hpp"
#include "automation/report_schedules.hpp"
#include "core/wall_commands.hpp"
#include "geometry/solid.hpp"
#include "io/document_io.hpp"
#include "io/report_csv.hpp"
#include "wall_opening_fixture.hpp"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace sketchy;

namespace {

void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

QString id(Id value) { return QString::number(value); }

QJsonObject report(const Document &doc, const QJsonObject &request) {
    return inspectDocument(doc, {{"apiVersion", 1},
                                 {"documentId", QString::fromStdString(doc.identity())},
                                 {"expectedRevision", QString::number(doc.revision())},
                                 {"query", "report.run"},
                                 {"request", request}})["data"]
        .toObject();
}

QJsonObject architectureRequest() {
    return {{"metrics", QJsonArray{"architecture"}}, {"precision", "full"}};
}

QJsonObject byId(const QJsonArray &rows, const QString &wanted) {
    for (const auto &value : rows)
        if (value.toObject()["id"] == wanted)
            return value.toObject();
    throw std::runtime_error("Expected architectural row is missing");
}

QByteArray read(const QString &path) {
    QFile file(path);
    check(file.open(QIODevice::ReadOnly), "Report export must be readable");
    return file.readAll();
}

bool hasWarning(const QJsonArray &warnings, const QString &kind, const QString &binding) {
    return warnings.contains(
        QJsonObject{{"kind", kind}, {"id", binding}, {"code", "broken_reference"}});
}

struct Plan {
    Id south{}, divider{}, door{}, window{}, ordinaryPlacement{};
};

Plan twoRooms(Document &doc) {
    const auto south = createWall(doc, WallPointNode{0, 0}, WallPointNode{10, 0}, .2,
                                  WallJustification::Center, 3, 2.5);
    const auto first = doc.wallGraph()->walls.at(south);
    const auto east = createWall(doc, first.end, WallPointNode{10, 6}, .2);
    const auto north = createWall(doc, doc.wallGraph()->walls.at(east).end, WallPointNode{0, 6}, .2);
    createWall(doc, doc.wallGraph()->walls.at(north).end, first.start, .2);
    const auto divider = createWall(doc, WallTeeNode{south, 4}, WallTeeNode{north, 6}, .2);
    const auto [door, window, sibling] = test::createWallOpeningFixture(doc);
    setWallOpening(doc, door, {divider, WallSide::Right, WallOpeningKind::Door, 1.5, 0, .9, 2.1});
    setWallOpening(doc, window, {south, WallSide::Left, WallOpeningKind::Window, 2, .8, 1, 1.2});
    return {south, divider, door, window, sibling};
}

void partialPlansAndBindings() {
    Document doc;
    const auto plan = twoRooms(doc);
    auto request = architectureRequest();
    request["architecture"] = QJsonObject{{"walls", QJsonArray{id(plan.divider)}},
                                           {"openings", QJsonArray{}}};
    const auto subset = report(doc, request);
    const auto filters = subset["metadata"].toObject()["filters"].toObject();
    const auto csv = reportCsv(subset);
    check(filters["architecture"] == request["architecture"] &&
              !csv.contains("#filters.architecture.rooms=") &&
              csv.contains("#filters.architecture.walls=" + id(plan.divider).toUtf8() + "\n") &&
              csv.contains("#filters.architecture.openings=\n"),
          "Report metadata distinguishes an empty pin list from an omitted one");

    const auto island = createWall(doc, WallPointNode{1, 2}, WallPointNode{2.5, 2}, .2);
    const auto partial = report(doc, architectureRequest());
    const auto architecture = partial["architecture"].toObject();
    const auto warnings = architecture["warnings"].toArray();
    check(architecture["rooms"].toArray().size() == 1 && warnings.size() == 1 &&
              warnings[0].toObject()["code"] == "unsupported_hole" &&
              warnings[0].toObject()["wallIds"].toArray().contains(id(island)) &&
              reportCsv(partial).contains(",,,,plan,unsupported_hole\n"),
          "An unsupported room island must disclose incomplete quantities in both formats");
}

void scheduleLifecycle(const QTemporaryDir &folder) {
    Document doc;
    const auto [south, divider, door, window, sibling] = twoRooms(doc);
    check(!report(doc, {}).contains("architecture"), "Architecture must be opt-in");
    check(!reportCsv(report(doc, {{"metrics", "all"}})).contains("\nroom,"),
          "The legacy all metric must retain its CSV sections");

    const auto request = architectureRequest();
    const auto initial = report(doc, request);
    const auto architecture = initial["architecture"].toObject();
    check(!initial.contains("counts") && !initial.contains("areas") && !initial.contains("volumes"),
          "An architecture-only request must omit the general geometry quantities");
    const auto rooms = architecture["rooms"].toArray();
    const auto walls = architecture["walls"].toArray();
    const auto openings = architecture["openings"].toArray();
    check(rooms.size() == 2 && walls.size() == 5 && openings.size() == 2 &&
              architecture["warnings"].toArray().isEmpty(),
          "Only authored architectural records belong in the report");

    const auto doorRow = byId(openings, id(door));
    const auto windowRow = byId(openings, id(window));
    const auto adjacent = doorRow["roomIds"].toArray();
    const auto windowRooms = windowRow["roomIds"].toArray();
    check(doorRow["wall"] == id(divider) && doorRow["kind"] == QString("door") &&
              doorRow["side"] == QString("right") && doorRow["width"] == QString("0.9") &&
              doorRow["height"] == QString("2.1") && doorRow["station"] == QString("1.5") &&
              adjacent.size() == 2,
          "The shared wall door must carry its cut dimensions and both rooms");
    check(windowRow["wall"] == id(south) && windowRow["sill"] == QString("0.8") &&
              windowRooms.size() == 1,
          "The carrier window must belong only to the adjacent tee segment");
    const auto leftId = windowRooms.first().toString();
    const auto rightId =
        (adjacent.first().toString() == leftId ? adjacent.last() : adjacent.first()).toString();
    check(byId(rooms, leftId)["netArea"] == QString("22.04") &&
              byId(rooms, leftId)["level"] == QString("2.5") &&
              byId(rooms, leftId)["wallIds"].toArray().contains(id(divider)) &&
              byId(rooms, leftId)["openingIds"].toArray() == QJsonArray{id(door), id(window)} &&
              byId(rooms, rightId)["netArea"] == QString("33.64"),
          "Room net areas must use finished faces and keep their architectural memberships");

    const auto dividerRow = byId(walls, id(divider));
    check(dividerRow["axisLength"] == QString("6") &&
              dividerRow["netVolume"] == QString("3.102") &&
              dividerRow["openingCount"].toInt() == 1,
          "The wall must report axis length and projected volume less its door cut");
    for (const auto &value : walls) {
        const auto row = value.toObject();
        const auto body = doc.bodies().at(row["id"].toString().toULongLong());
        const auto solid = inspectSolid(body->surface, body->topology);
        check(solid.volume &&
                  std::abs(row["netVolume"].toString().toDouble() - *solid.volume) < tolerance,
              "Net wall volumes must agree with the native wall solids");
    }

    auto pinned = request;
    pinned["architecture"] = QJsonObject{{"rooms", QJsonArray{leftId, rightId}},
                                         {"walls", QJsonArray{id(divider)}},
                                         {"openings", QJsonArray{id(door), id(window)}}};
    const auto saved = saveReportSchedule(doc, reportScheduleStorePath(), "Two rooms", pinned);
    check(saved["schedule"].toObject()["request"].toObject() == pinned,
          "The schedule must store exact architectural bindings");

    slideWall(doc, divider, -1);
    const auto moved = report(doc, pinned);
    const auto updated = moved["architecture"].toObject();
    const auto movedRooms = updated["rooms"].toArray();
    check(movedRooms.size() == 2 && updated["warnings"].toArray().isEmpty() &&
              byId(movedRooms, leftId)["netArea"] == QString("27.84") &&
              byId(movedRooms, rightId)["netArea"] == QString("27.84") &&
              updated["walls"].toArray() == QJsonArray{dividerRow} &&
              byId(updated["openings"].toArray(), id(door)) == doorRow,
          "A moved divider must recompute both room areas under their existing bindings");

    const auto reopened = decodeContainer(encodeContainer(doc));
    check(report(reopened, pinned)["architecture"] == moved["architecture"],
          "Native reload must resolve the same architecture and IDs");

    doc.setDisplayUnits(DisplayUnit::Millimeters);
    const auto mm = report(doc, pinned);
    const auto units = mm["metadata"].toObject()["units"].toObject();
    const auto area = byId(mm["architecture"].toObject()["rooms"].toArray(), leftId).value("netArea");
    // Full precision rounds in display units. Converting a footprint to mm² can expose
    // the last few bits of the area computed from the projected vertices.
    check(units["length"] == "mm" && units["area"] == "mm2" &&
              std::abs(area.toString().toDouble() - 27840000.) < 1e-6,
          "Architecture must use the report display units");
    doc.undo();

    detachWallEnd(doc, divider, false, {5, 5.5});
    const auto merged = report(doc, request)["architecture"].toObject();
    check(merged["rooms"].toArray().size() == 1,
          "The unrestricted report should find the newly joined room");
    const auto brokenRooms = report(doc, pinned)["architecture"].toObject();
    const auto roomWarnings = brokenRooms["warnings"].toArray();
    check(brokenRooms["rooms"].toArray().isEmpty() && roomWarnings.size() == 2 &&
              hasWarning(roomWarnings, "room", leftId) && hasWarning(roomWarnings, "room", rightId) &&
              byId(brokenRooms["openings"].toArray(), id(door))["roomIds"].toArray().size() == 1,
          "Old room bindings must break without substituting the new room");
    detachWallOpening(doc, door);
    check(doc.instances().contains(door) && doc.instances().contains(sibling),
          "Detached and ordinary placements still exist as components");
    const auto broken = report(doc, pinned);
    const auto brokenArchitecture = broken["architecture"].toObject();
    check(brokenArchitecture["openings"].toArray().size() == 1 &&
              hasWarning(brokenArchitecture["warnings"].toArray(), "opening", id(door)) &&
              byId(brokenArchitecture["walls"].toArray(), id(divider))["openingCount"].toInt() == 0,
          "The continued presence of the detached component must not resolve its opening binding");

    ReportFileOptions options;
    options.schedule = "Two rooms";
    options.path = folder.filePath("two-rooms.json");
    writeReportFile(doc, options);
    auto expected = broken;
    auto metadata = expected["metadata"].toObject();
    metadata["schedule"] = options.schedule;
    expected["metadata"] = metadata;
    check(QJsonDocument::fromJson(read(options.path)).object() == expected,
          "Scheduled JSON must agree with the current report, including broken bindings");
    options.path = folder.filePath("two-rooms.csv");
    writeReportFile(doc, options);
    const auto csv = read(options.path);
    check(csv == reportCsv(expected) &&
              csv.contains("wall," + id(divider).toUtf8() + ",,,,netVolume,") &&
              csv.contains("opening," + id(window).toUtf8() + ",,,,sill,0.8\n") &&
              csv.contains("architecture_warning," + leftId.toUtf8() + ",,,,room,broken_reference\n") &&
              csv.contains("architecture_warning," + id(door).toUtf8() + ",,,,opening,broken_reference\n"),
          "CSV must retain the JSON quantities, identities and warnings");

    doc.undo();
    doc.undo();
    check(report(doc, pinned)["architecture"] == moved["architecture"],
          "Undo must restore both room and opening bindings");
    doc.redo();
    doc.redo();
    check(report(doc, pinned)["architecture"] == broken["architecture"],
          "Redo must restore warnings and current quantities");
}

void wallBindingDoesNotFollowNeighbor() {
    Document doc;
    const auto first = createWall(doc, WallPointNode{0, 0}, WallPointNode{4, 0}, .2);
    auto request = architectureRequest();
    request["architecture"] =
        QJsonObject{{"walls", QJsonArray{id(first)}}, {"rooms", QJsonArray{}},
                    {"openings", QJsonArray{}}};
    check(report(doc, request)["architecture"].toObject()["walls"].toArray().size() == 1,
          "A live wall binding must resolve");
    doc.undo();
    const auto replacement = createWall(doc, WallPointNode{0, 0}, WallPointNode{4, 0}, .2);
    check(first != replacement, "Wall IDs must not be recycled");
    const auto architecture = report(doc, request)["architecture"].toObject();
    check(architecture["walls"].toArray().isEmpty() &&
              hasWarning(architecture["warnings"].toArray(), "wall", id(first)),
          "A coincident wall with another ID must not resolve a broken binding");
}

} // namespace

int main(int argc, char **argv) {
    try {
        QCoreApplication app(argc, argv);
        QTemporaryDir folder;
        check(folder.isValid(), "Could not create report test directory");
        qputenv("HOME", folder.path().toUtf8());
        qputenv("XDG_DATA_HOME", folder.filePath("data").toUtf8());
        QCoreApplication::setOrganizationName("SketchyUp");
        QCoreApplication::setApplicationName("Wall Report Tests");
        check(reportScheduleStorePath().startsWith(folder.path() + "/"),
              "Schedules must use the isolated test directory");
        partialPlansAndBindings();
        scheduleLifecycle(folder);
        wallBindingDoesNotFollowNeighbor();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
