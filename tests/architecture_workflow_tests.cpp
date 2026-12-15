#include "architecture_fixture.hpp"
#include "automation/commands.hpp"
#include "automation/inspection.hpp"
#include "core/clearance.hpp"
#include "core/component_records.hpp"
#include "core/placement_layout.hpp"
#include "core/report.hpp"
#include "core/wall_rooms.hpp"
#include "geometry/solid.hpp"
#include "io/document_io.hpp"
#include "io/report_csv.hpp"
#include "io/sheet_export.hpp"
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <algorithm>
#include <iostream>
#include <limits>
#include <string_view>

using namespace sketchy;
using namespace sketchy::architecture_test;

namespace {

QJsonObject request(const Document &doc, QJsonObject fields) {
    fields["apiVersion"] = 1;
    fields["documentId"] = QString::fromStdString(doc.identity());
    fields["expectedRevision"] = QString::number(doc.revision());
    return fields;
}

QJsonObject query(const Document &doc, const QString &name, QJsonObject fields = {}) {
    fields["query"] = name;
    return inspectDocument(doc, request(doc, fields))["data"].toObject();
}

std::map<QString, Id> namedBodies(const Document &doc) {
    std::map<QString, Id> names;
    const auto items = query(doc, "entities.query")["items"].toArray();
    for (const auto &value : items) {
        const auto item = value.toObject();
        const auto name = item["name"].toString();
        const auto id = item["ref"].toObject()["body"].toString().toULongLong();
        check(id != 0, "Entity discovery returned an invalid body reference");
        check(names.emplace(name, id).second, "Duplicate root name: " + name.toStdString());
    }
    return names;
}

double rounded(double value) { return std::round(value * 1e8) / 1e8; }

QJsonArray point(Vec3 v) { return {rounded(v.x), rounded(v.y), rounded(v.z)}; }

void checkPoint(const QJsonArray &observed, Vec3 expected, const std::string &what) {
    check(observed.size() == 3, what + " must have three coordinates");
    near(observed[0].toDouble(), expected.x, what + " X");
    near(observed[1].toDouble(), expected.y, what + " Y");
    near(observed[2].toDouble(), expected.z, what + " Z");
}

struct Bounds {
    Vec3 minimum, maximum;
};

// Measure stored world geometry independently of the distribution implementation.
Bounds worldBounds(const Document &doc, Id id) {
    const auto world = doc.worldTransform(id);
    const double inf = std::numeric_limits<double>::infinity();
    Bounds bounds{{inf, inf, inf}, {-inf, -inf, -inf}};
    for (const auto &[vertex, local] : doc.bodies().at(id)->surface.vertices) {
        const auto p = world.point(local);
        bounds.minimum = {std::min(bounds.minimum.x, p.x), std::min(bounds.minimum.y, p.y),
                          std::min(bounds.minimum.z, p.z)};
        bounds.maximum = {std::max(bounds.maximum.x, p.x), std::max(bounds.maximum.y, p.y),
                          std::max(bounds.maximum.z, p.z)};
    }
    check(std::isfinite(bounds.minimum.x), "Expected a solid furniture body");
    return bounds;
}

double finish(const Document &doc, Id wall, const char *role, bool useX) {
    const auto &body = *doc.bodies().at(wall);
    const Id face = doc.wallGraph()->walls.at(wall).roles.faces.at(role);
    const auto world = doc.worldTransform(wall);
    const auto coordinate = [&](Id id) {
        const auto p = world.point(body.surface.vertices.at(id));
        return useX ? p.x : p.y;
    };
    const auto &loops = body.surface.faces.at(face).loops;
    const auto value = coordinate(loops.front().front());
    for (const auto &loop : loops)
        for (Id id : loop)
            near(coordinate(id), value, "Wall finish is planar along its expected axis");
    return value;
}

Id planView(const Document &doc) {
    check(doc.drawingSheets().size() == 1 && doc.drawingViews().size() == 1 &&
              doc.drawingItems().size() == 1,
          "Expected one sheet, one linked plan view and one dimension");
    const auto &[sheet, record] = *doc.drawingSheets().begin();
    const auto &[view, drawing] = *doc.drawingViews().begin();
    check(record->name == sheetName && record->number == "A-151" && drawing->name == viewName &&
              drawing->sheet == sheet && drawing->scaleDenominator == 50,
          "Expected the named A-151 plan at 1:50");
    return view;
}

bool hasFinding(const SheetExportPreflight &preflight, const std::string &code) {
    return std::ranges::any_of(preflight.findings, [&](const auto &finding) {
        return finding.code == code;
    });
}

QJsonObject normalized(const Document &doc) {
    const auto names = namedBodies(doc);
    const Id south = names.at(southName), east = names.at(eastName), north = names.at(northName);
    const Id west = names.at(westName), divider = names.at(dividerName);
    const Id door = names.at(doorName), window = names.at(windowName);
    check(doc.wallGraph().has_value(), "Missing wall graph");
    const auto &graph = *doc.wallGraph();
    check(graph.walls.size() == 5 && graph.nodes.size() == 6 && graph.openings.size() == 2 &&
              graph.rules.size() == 2,
          "Expected five walls, six nodes, two openings and two driving rules");
    check(graph.height == 3 && graph.elevation == 0, "Expected a 3 m wall height at grade");
    const auto &shared = graph.walls.at(divider);
    const auto &start = std::get<WallTeeNode>(graph.nodes.at(shared.start));
    const auto &end = std::get<WallTeeNode>(graph.nodes.at(shared.end));
    check(start.carrier == south && end.carrier == north, "Divider must retain both carrier joins");

    // Compute the two rectangles from stored finish faces, independent of room extraction.
    const double depth = finish(doc, north, "left", false) - finish(doc, south, "left", false);
    const double westWidth = finish(doc, divider, "left", true) - finish(doc, west, "left", true);
    const double eastWidth = finish(doc, east, "left", true) - finish(doc, divider, "right", true);
    const auto rooms = deriveWallRooms(doc);
    check(rooms.diagnostics.empty() && rooms.rooms.size() == 2, "Expected two resolved rooms");

    ReportRequest request;
    request.counts = request.areas = request.volumes = false;
    request.architecture.emplace();
    const auto report = runReport(doc, request);
    check(report.architecture.has_value(), "Missing architectural quantities");
    const auto &quantities = *report.architecture;
    check(quantities.warnings.empty() && quantities.rooms.size() == 2 &&
              quantities.walls.size() == 5 && quantities.openings.size() == 2,
          "Expected complete room, wall and opening quantities");

    QJsonObject roomJson, wallJson, openingJson;
    for (const auto &row : quantities.rooms) {
        const bool isWest = row.wallIds.contains(west);
        const auto outside = isWest ? west : east;
        const auto room = std::ranges::find(rooms.rooms, row.id, &WallRoom::id);
        check(room != rooms.rooms.end() && room->footprint.size() == 4 &&
                  row.wallIds == std::set<Id>{south, north, divider, outside} &&
                  row.openingIds == std::set<Id>{door, window},
              "Room quantities must reference its actual walls and both divider cuts");
        const double physicalArea = (isWest ? westWidth : eastWidth) * depth;
        near(room->signedNetArea, physicalArea, "Room footprint area agrees with fitted planes");
        near(row.netArea, physicalArea, "Room report area agrees with fitted planes");
        near(row.level, 0, "Room level");
        roomJson[isWest ? "west" : "east"] = rounded(row.netArea);
    }
    check(roomJson.size() == 2, "Expected one room on each side of the divider");
    for (const auto &wall : quantities.walls) {
        const auto &body = *doc.bodies().at(wall.id);
        const auto shell = analyzeSolidShells(body.surface, body.topology);
        check(shell.report.volume.has_value(), "Architectural wall must be a solid");
        near(wall.netVolume, *shell.report.volume, "Wall quantity agrees with the cut solid");
        wallJson[QString::fromStdString(wall.name)] =
            QJsonObject{{"axisLength", rounded(wall.axisLength)},
                        {"netVolume", rounded(wall.netVolume)},
                        {"openingCount", int(wall.openingCount)}};
    }
    for (const auto &opening : quantities.openings) {
        const auto &binding = graph.openings.at(opening.id);
        const auto &rule = std::get<WallFixedOffset>(graph.rules.at(opening.id));
        const bool isDoor = opening.id == door;
        check((isDoor || opening.id == window) && opening.wall == divider &&
                  opening.roomIds.size() == 2 && opening.roomIds[0] != opening.roomIds[1] &&
                  std::ranges::all_of(opening.roomIds, [&](const auto &id) {
                      return std::ranges::find(rooms.rooms, id, &WallRoom::id) != rooms.rooms.end();
                  }) &&
                  rule.wall == divider &&
                  rule.anchor == (isDoor ? WallRuleAnchor::Start : WallRuleAnchor::Opening) &&
                  rule.driver == (isDoor ? Id{} : door) &&
                  opening.kind == (isDoor ? WallOpeningKind::Door : WallOpeningKind::Window) &&
                  opening.side == (isDoor ? WallSide::Right : WallSide::Left) &&
                  opening.kind == binding.kind && opening.side == binding.side,
              "Opening must retain its host, role, room relationships and rule dependency");
        near(opening.station, binding.station, "Reported opening station equals its binding");
        near(opening.width, binding.width, "Reported opening width equals its binding");
        near(opening.height, binding.height, "Reported opening height equals its binding");
        near(opening.sill, binding.sill, "Reported opening sill equals its binding");
        const auto &wall = *doc.bodies().at(divider);
        const auto world = doc.worldTransform(divider);
        const auto role = std::string(isDoor ? "door/" : "window/") + std::to_string(opening.id) +
                          (isDoor ? "/right" : "/left");
        const auto rim = [&](const char *corner) {
            return world.point(wall.surface.vertices.at(shared.roles.vertices.at(role + corner)));
        };
        const auto bottom = rim("/low-bottom"), top = rim("/high-top");
        near((bottom.y + top.y) / 2, opening.station, "Wall cut center matches opening station");
        near(top.y - bottom.y, opening.width, "Width of the actual wall cut");
        near(top.z - bottom.z, opening.height, "Height of the actual wall cut");
        near(bottom.z, opening.sill, "Actual wall cut sill");
        openingJson[isDoor ? doorName : windowName] =
            QJsonObject{{"station", rounded(opening.station)}, {"width", rounded(opening.width)},
                        {"height", rounded(opening.height)}, {"sill", rounded(opening.sill)},
                        {"ruleOffset", rounded(rule.offset)},
                        {"origin", point(doc.worldTransform(opening.id).point({}))}};
    }

    QJsonObject furnitureJson;
    std::array<Id, furniture.size()> ids{};
    for (std::size_t i = 0; i < furniture.size(); ++i) {
        ids[i] = names.at(furniture[i].name);
        const auto box = worldBounds(doc, ids[i]);
        furnitureJson[furniture[i].name] =
            QJsonObject{{"minimum", point(box.minimum)}, {"maximum", point(box.maximum)}};
    }
    const auto clearance = measureClearances(doc, ids);
    check(clearance.pairsExamined == 3 && clearance.findings.size() == 3,
          "Expected one clearance measurement per furniture pair");
    QJsonObject distances;
    for (const auto &pair : clearance.findings) {
        check(pair.classification == ClearanceClass::Separated && pair.distance.has_value(),
              "All furniture pairs must be separated solids");
        auto first = std::ranges::find(ids, pair.first);
        auto second = std::ranges::find(ids, pair.second);
        check(first != ids.end() && second != ids.end(), "Clearance references unknown furniture");
        if (first > second)
            std::swap(first, second);
        const auto left = worldBounds(doc, *first), right = worldBounds(doc, *second);
        near(*pair.distance, right.minimum.x - left.maximum.x,
             "For these boxes the clearance is the horizontal gap");
        distances[QString(furniture[first - ids.begin()].name) + " / " +
                  furniture[second - ids.begin()].name] = rounded(*pair.distance);
    }

    const Id view = planView(doc);
    const auto viewState = evaluateDrawingView(doc, view).state;
    const auto dim = evaluateDrawingItem(doc, doc.drawingItems().begin()->first);
    check(dim.state == DrawingItemState::Current && dim.valueMetres.has_value() &&
              dim.anchors.size() == 2,
          "Associative room dimension must resolve both anchors");
    near(*dim.valueMetres, westWidth, "Sheet dimension matches west finished width");
    const auto preflight = preflightSheetExport(doc, {});
    check(preflight.pages.size() == 1 && !hasFinding(preflight, "itemBroken"),
          "Expected one export page with no broken item");
    return {{"divider", QJsonObject{{"axisX", rounded(doc.worldTransform(divider).point({}).x)},
                                   {"southStation", rounded(start.station)},
                                   {"northStation", rounded(end.station)}}},
            {"rooms", roomJson}, {"walls", wallJson}, {"openings", openingJson},
            {"furniture", furnitureJson}, {"clearances", distances},
            {"sheet", QJsonObject{{"viewState", drawingViewStateName(viewState)},
                                  {"roomWidthMetres", rounded(*dim.valueMetres)},
                                  {"dimensionText", QString::fromStdString(dim.text)},
                                  {"exportBlocked", preflight.blocked()},
                                  {"viewChanged", hasFinding(preflight, "viewChanged")}}}};
}

QJsonObject verify(const Document &doc, bool moved) {
    const auto state = normalized(doc);
    const auto divider = state["divider"].toObject();
    near(divider["axisX"].toDouble(), moved ? 5 : 4, "Divider's world X");
    near(divider["southStation"].toDouble(), moved ? 5 : 4, "South tee station");
    near(divider["northStation"].toDouble(), moved ? 5 : 6, "North tee station");

    const auto rooms = state["rooms"].toObject();
    near(rooms["west"].toDouble(), moved ? 27.84 : 22.04, "West net floor area");
    near(rooms["east"].toDouble(), moved ? 27.84 : 33.64, "East net floor area");
    const auto walls = state["walls"].toObject();
    const auto checkWall = [&](const char *name, double axis, double volume, int count) {
        const auto row = walls[name].toObject();
        check(!row.isEmpty(), "Missing wall quantity for " + std::string(name));
        near(row["axisLength"].toDouble(), axis, std::string(name) + " axis length");
        near(row["netVolume"].toDouble(), volume, std::string(name) + " net volume");
        check(row["openingCount"].toInt(-1) == count, std::string(name) + " opening count");
    };
    // Centered 0.2 m walls at 3 m height. Corner mitres balance at the perimeter.
    // The divider stops at both inside faces, then loses both full-thickness cuts.
    checkWall(southName, 10, 6, 0);
    checkWall(eastName, 6, 3.6, 0);
    checkWall(northName, 10, 6, 0);
    checkWall(westName, 6, 3.6, 0);
    checkWall(dividerName, 6, (5.8 * 3 - .9 * 2.1 - 1 * 1.2) * .2, 2);

    const auto openings = state["openings"].toObject();
    const auto checkOpening = [&](const char *name, double station, double width, double height,
                                  double sill, double ruleOffset) {
        const auto row = openings[name].toObject();
        check(!row.isEmpty(), "Missing opening quantity for " + std::string(name));
        near(row["station"].toDouble(), station, std::string(name) + " station");
        near(row["width"].toDouble(), width, std::string(name) + " width");
        near(row["height"].toDouble(), height, std::string(name) + " height");
        near(row["sill"].toDouble(), sill, std::string(name) + " sill");
        near(row["ruleOffset"].toDouble(), ruleOffset, std::string(name) + " fixed offset");
    };
    checkOpening(doorName, 1.5, .9, 2.1, 0, 1.5);
    checkOpening(windowName, 4, 1, 1.2, .8, 2.5);

    const auto placements = state["furniture"].toObject();
    const auto x = moved ? std::array{.5, 1.625, 3.} : std::array{.5, 1.5, 3.};
    for (std::size_t i = 0; i < furniture.size(); ++i) {
        const auto &item = furniture[i];
        const auto box = placements[item.name].toObject();
        checkPoint(box["minimum"].toArray(), {x[i], 2.5, 0}, std::string(item.name) + " minimum");
        checkPoint(box["maximum"].toArray(), {x[i] + item.width, 2.5 + item.depth, item.height},
                   std::string(item.name) + " maximum");
    }
    const auto clearance = state["clearances"].toObject();
    near(clearance["West Bench / Middle Cabinet"].toDouble(), moved ? .375 : .25, "First gap");
    near(clearance["Middle Cabinet / East Chest"].toDouble(), moved ? .375 : .5, "Second gap");
    near(clearance["West Bench / East Chest"].toDouble(), 1.75, "Fixed anchor clearance");

    const auto sheet = state["sheet"].toObject();
    near(sheet["roomWidthMetres"].toDouble(), moved ? 4.8 : 3.8, "Associative sheet dimension");
    check(sheet["dimensionText"] == (moved ? "4800" : "3800") &&
              sheet["viewState"] == (moved ? "stale" : "current") &&
              sheet["exportBlocked"] == moved && sheet["viewChanged"] == moved,
          "Sheet preflight must distinguish current geometry from an unaccepted revision");
    return state;
}

void verifyReportOutput(const Document &doc) {
    const auto data = query(doc, "report.run",
                            {{"request", QJsonObject{{"metrics", QJsonArray{"architecture"}},
                                                      {"precision", 6}}}});
    const auto architecture = data["architecture"].toObject();
    const auto roomRows = architecture["rooms"].toArray();
    const auto wallRows = architecture["walls"].toArray();
    const auto openingRows = architecture["openings"].toArray();
    check(roomRows.size() == 2 && wallRows.size() == 5 && openingRows.size() == 2 &&
              architecture["warnings"].toArray().isEmpty(),
          "Shared report.run must expose the architectural quantities");
    const auto csv = reportCsv(data).split('\n');
    const auto compareColumn = [&](const QJsonArray &rows, const char *section, const char *metric) {
        for (const auto &value : rows) {
            const auto row = value.toObject();
            const auto expected = QString(section) + "," + row["id"].toString() + ",,,," + metric +
                                  "," + row[metric].toVariant().toString();
            check(csv.contains(expected.toUtf8()),
                  "JSON and CSV differ for " + std::string(section) + " " + metric);
        }
    };
    compareColumn(roomRows, "room", "netArea");
    compareColumn(wallRows, "wall", "netVolume");
    compareColumn(wallRows, "wall", "openingCount");
    compareColumn(openingRows, "opening", "width");

    const auto missing = query(doc, "report.run",
        {{"request", QJsonObject{{"metrics", QJsonArray{"architecture"}},
                                 {"architecture", QJsonObject{{"walls", QJsonArray{"999999"}},
                                                              {"rooms", QJsonArray{}},
                                                              {"openings", QJsonArray{}}}}}}});
    const auto selected = missing["architecture"].toObject();
    const auto warnings = selected["warnings"].toArray();
    check(selected["rooms"].toArray().isEmpty() && selected["walls"].toArray().isEmpty() &&
              selected["openings"].toArray().isEmpty() && warnings.size() == 1 &&
              warnings[0].toObject()["kind"] == "wall" &&
              warnings[0].toObject()["id"] == "999999" &&
              warnings[0].toObject()["code"] == "broken_reference",
          "Report must flag a missing wall binding without reassigning it");
}

void blockedOpening(Document &doc, Id divider, Id door) {
    const auto before = encodeContainer(doc);
    const auto history = doc.history();
    const auto revision = doc.revision();
    bool refused = false;
    try {
        const QJsonObject impossible{{"command", "wall.opening.set"}, {"wall", QString::number(divider)},
                                     {"placement", QString::number(door)}, {"side", "right"},
                                     {"kind", "door"}, {"station", 1.5}, {"sill", 0},
                                     {"width", 6}, {"height", 2.1}};
        executeBatch(doc, request(doc, {{"commands", QJsonArray{impossible}}}));
    } catch (const ValidationOracleMismatch &) {
        throw;
    } catch (const std::exception &error) {
        const std::string_view reason(error.what());
        check(reason.find("WALL_RULE_CLEARANCE") != std::string_view::npos &&
                  reason.find("too close to a wall end") != std::string_view::npos,
              "Unexpected opening refusal: " + std::string(reason));
        refused = true;
    }
    check(refused && encodeContainer(doc) == before && doc.revision() == revision &&
              doc.history().position == history.position && doc.history().total == history.total &&
              doc.history().bytes == history.bytes,
          "Impossible opening must preserve geometry, rules, sheet, revision and history");
}

QJsonValue resolveRecipe(const QJsonValue &value, const std::map<QString, Id> &names) {
    if (value.isArray()) {
        QJsonArray resolved;
        for (const auto &item : value.toArray())
            resolved.append(resolveRecipe(item, names));
        return resolved;
    }
    if (value.isObject()) {
        auto object = value.toObject();
        if (object.size() == 1 && object["name"].isString())
            return QString::number(names.at(object["name"].toString()));
        for (auto it = object.begin(); it != object.end(); ++it)
            it.value() = resolveRecipe(it.value(), names);
        return object;
    }
    return value;
}

void verifyRecipe(Document doc, const QJsonObject &expected) {
    QFile file(QStringLiteral(SOURCE_DIR "/examples/architecture-revision.json"));
    check(file.open(QIODevice::ReadOnly), "Cannot read the architecture revision recipe");
    QJsonParseError parse;
    const auto recipe = QJsonDocument::fromJson(file.readAll(), &parse);
    check(parse.error == QJsonParseError::NoError && recipe.isArray(),
          "Architecture revision recipe must contain a command array");
    const auto commands = resolveRecipe(recipe.array(), namedBodies(doc)).toArray();
    const auto result = executeBatch(doc, request(doc, {{"commands", commands}}));
    check(result["assertions"].toArray().size() == 2,
          "Measured recipe must execute both geometry and clearance assertions");
    check(verify(doc, true) == expected, "Measured recipe must match the native prepared edit");
}

void verifyPdf(const Document &doc, const QString &path) {
    try {
        renderSheetsPdf(doc, {});
        throw std::runtime_error("Changed sheet exported without explicit opt-in");
    } catch (const SheetExportError &error) {
        check(error.code() == "EXPORT_BLOCKED", "Unexpected sheet export refusal");
    }
    SheetExportOptions options;
    options.allowChanged = true;
    const auto pdf = exportSheetsPdf(doc, options, path);
    check(pdf.bytes.startsWith("%PDF-") && pdf.report["pageCount"] == 1 &&
              pdf.report["exportedAsIs"].toArray().size() == 1 &&
              !pdf.preflight.blocked() && hasFinding(pdf.preflight, "viewChanged"),
          "Shared export must publish one changed plan page with a reconciliation finding");
    auto accepted = doc.readSnapshot();
    acceptPlanView(accepted, planView(accepted));
    check(!preflightSheetExport(accepted, {}).blocked(), "Reaccepting the revised view clears preflight");
    near(*evaluateDrawingItem(accepted, accepted.drawingItems().begin()->first).valueMetres,
         4.8, "Reaccepted plan sheet retains the revised dimension");
}

Document manualWorkflow(Document doc, const QTemporaryDir &scratch) {
    const auto initial = verify(doc, false);
    verifyReportOutput(doc);
    const auto names = namedBodies(doc);
    const Id divider = names.at(dividerName);
    blockedOpening(doc, divider, names.at(doorName));
    const auto before = doc.readSnapshot();
    const auto position = doc.history().position;
    const auto base = encodeContainer(doc);
    const Id start = names.at(furniture.front().name), end = names.at(furniture.back().name);
    const Id middle = names.at(furniture[1].name);
    const auto edit = doc.prepareEdit([&](Document &candidate) {
        auto staged = candidate.readSnapshot();
        slideWall(staged, divider, -1);
        distributePlacements(staged, {start, middle, end}, {0, LayoutAxis::X}, start, end);

        // Both native operations preserve all body IDs. The staged snapshots
        // already contain their resolved drawing anchors and opening placements.
        Edit combined{"Revise two-room plan", {}};
        appendSceneMetadataChanges(combined, candidate, staged);
        for (const auto &[id, body] : candidate.bodies()) {
            const auto &after = staged.bodies().at(id);
            if (body != after)
                combined.changes.push_back({id, body, after, {}, {}, {}, true});
        }
        candidate.apply(std::move(combined), candidate.revision());
    });
    const auto preview = verify(edit.snapshot(), true);
    check(encodeContainer(doc) == base && doc.history().position == position,
          "Preparing both operations must leave the live document and history untouched");
    doc.applyPrepared(edit);
    check(doc.history().position == position + 1 && verify(doc, true) == preview,
          "Wall slide and distribution must publish the preview as one history item");
    for (Id id : {names.at(doorName), names.at(windowName)}) {
        const auto displacement = doc.worldTransform(id).point({}) - before.worldTransform(id).point({});
        near(displacement.x, 1, "Hosted opening follows the divider east");
        near(displacement.y, 0, "Hosted opening retains its station along the wall");
        near(displacement.z, 0, "Hosted opening retains its height");
    }
    doc.undo();
    check(doc.canRedo() && verify(doc, false) == initial, "One undo restores the original plan and sheet");
    blockedOpening(doc, divider, names.at(doorName));
    check(doc.canRedo(), "The refused opening preserves the available redo");
    doc.redo();
    check(verify(doc, true) == preview, "One redo restores the complete revision");

    const auto path = scratch.filePath("manual.sketchyup");
    saveDocument(doc, path);
    auto reopened = loadDocument(path);
    check(verify(reopened, true) == preview, "Saved plan retains the full revised workflow state");
    verifyReportOutput(reopened);
    verifyPdf(reopened, scratch.filePath("revision.pdf"));
    verifyRecipe(decodeContainer(base), preview);
    return reopened;
}

void writeNew(Document &doc, const QString &path) {
    check(!QFileInfo::exists(path), "Output document already exists");
    saveDocument(doc, path);
}

} // namespace

int main(int argc, char **argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    try {
        const auto args = app.arguments();
        const auto option = args.value(1);
        check(args.size() == 1 ||
                  (args.size() == 3 && (option == "--write-fixture" || option == "--write-manual" ||
                                        option == "--verify" || option == "--normalize")),
              "Usage: architecture_workflow_tests [--write-fixture FILE | --write-manual FILE | "
              "--verify FILE | --normalize FILE]");
        if (option == "--normalize") {
            const auto doc = loadDocument(args[2]);
            std::cout << QJsonDocument(normalized(doc)).toJson(QJsonDocument::Compact).constData() << '\n';
            return 0;
        }
        if (option == "--verify") {
            const auto doc = loadDocument(args[2]);
            verify(doc, true);
            return 0;
        }

        auto doc = createFixture(QStringLiteral(SOURCE_DIR));
        if (option == "--write-fixture") {
            verify(doc, false);
            writeNew(doc, args[2]);
            return 0;
        }
        if (args.size() == 1) {
            const auto shipped = loadDocument(QStringLiteral(SOURCE_DIR "/examples/architecture-plan.sketchyup"));
            check(verify(shipped, false) == verify(doc, false),
                  "The shipped example must agree with the generated plan");
        }
        const QTemporaryDir scratch;
        check(scratch.isValid(), "Cannot make an architecture workflow test directory");
        const auto base = scratch.filePath("fixture.sketchyup");
        saveDocument(doc, base);
        auto revised = manualWorkflow(loadDocument(base), scratch);
        if (option == "--write-manual")
            writeNew(revised, args[2]);
        std::cout << "Two-room architecture workflow passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
