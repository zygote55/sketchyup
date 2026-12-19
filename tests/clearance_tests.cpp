#include "automation/inspection_session.hpp"
#include "core/clearance.hpp"
#include "core/components.hpp"
#include "core/solid_boolean.hpp"
#include "io/document_io.hpp"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <cmath>
#include <iostream>
#include <numbers>

using namespace sketchy;
namespace {
void check(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}

Id prism(Document &doc, std::vector<Vec3> base, double height = 1) {
    const auto id = doc.addFace({base});
    doc.extrude(id, doc.bodies().at(id)->surface.faces.begin()->first, height);
    return id;
}

Id box(Document &doc, Vec3 p = {}, double size = 1) {
    return prism(doc, {p, p + Vec3{size, 0, 0}, p + Vec3{size, size, 0}, p + Vec3{0, size, 0}},
                 size);
}

ClearanceFinding pair(const Document &doc, Id a, Id b, ClearanceClass expected,
                      ClearanceLimits limits = {}) {
    const auto report = measureClearances(doc, std::array{b, a}, limits);
    const auto result = report.findings.at(0);
    if (result.classification != expected)
        throw std::runtime_error(std::string("Expected ") + clearanceClassName(expected) + ", got " +
                                 clearanceClassName(result.classification) + " " + result.reason +
                                 " " + result.firstIssue + " " + result.secondIssue);
    check(result.first == std::min(a, b) && result.second == std::max(a, b), "Pair order");
    return result;
}

void near(std::optional<double> value, double expected, double epsilon = 1e-9) {
    check(value && std::abs(*value - expected) <= epsilon, "Unexpected measurement");
}

QJsonObject request(const Document &doc, QJsonArray bodies) {
    return {{"apiVersion", 1}, {"documentId", QString::fromStdString(doc.identity())},
            {"expectedRevision", QString::number(doc.revision())},
            {"query", clearanceInspectionQuery}, {"bodies", bodies}};
}

QJsonObject data(const QJsonObject &result) { return result["data"].toObject(); }

QJsonObject row(const QJsonObject &page) { return page["items"].toArray().at(0).toObject(); }

void rejects(const Document &doc, const QJsonObject &query, const char *code) {
    try {
        inspectDocument(doc, query);
    } catch (const InspectionError &error) {
        check(error.code() == code, error.what());
        return;
    }
    throw std::runtime_error(std::string("Expected refusal ") + code);
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        const auto separated = ClearanceClass::Separated, contact = ClearanceClass::Contact,
                   overlap = ClearanceClass::Interference, contained = ClearanceClass::Containment,
                   unknown = ClearanceClass::Indeterminate;
        Document doc;
        const auto a = box(doc);
        const auto gap = box(doc, {1.25, 0, 0});
        near(pair(doc, a, gap, separated).distance, .25);
        near(pair(doc, a, box(doc, {1.25, 1.25, 1.25}), separated).distance,
             std::sqrt(3.) * .25);
        near(pair(doc, a, box(doc, {1, 0, 0}), contact).distance, 0);
        near(pair(doc, a, box(doc, {1, 1, 0}), contact).distance, 0);
        near(pair(doc, a, box(doc, {1, 1, 1}), contact).distance, 0);
        near(pair(doc, a, box(doc, {1 + clearanceContactTolerance / 2, 0, 0}), contact).distance,
             clearanceContactTolerance / 2);
        near(pair(doc, a, box(doc, {1 + clearanceContactTolerance * 2, 0, 0}), separated).distance,
             clearanceContactTolerance * 2);
        near(pair(doc, a, box(doc, {.5, 0, 0}), overlap).intersectionVolume, .5);
        near(pair(doc, a, box(doc, {1 - clearanceContactTolerance / 2, 0, 0}), overlap)
                 .intersectionVolume, clearanceContactTolerance / 2);
        const auto inside = pair(doc, a, box(doc, {.25, .25, .25}, .5), contained);
        check(inside.firstContainsSecond && !inside.secondContainsFirst, "Containment direction");
        near(inside.distance, 0);
        near(inside.intersectionVolume, .125);
        const auto coincident = pair(doc, a, box(doc), contained);
        check(coincident.firstContainsSecond && coincident.secondContainsFirst, "Equal material");
        const auto touchingInside = pair(doc, a, box(doc, {0, .25, .25}, .5), contained);
        check(touchingInside.firstContainsSecond, "Containment with boundary contact");

        for (bool innerFirst : {false, true}) {
            Document flush;
            const auto first = box(flush, {}, innerFirst ? .5 : 1);
            const auto second = box(flush, {}, innerFirst ? 1 : .5);
            const auto innerBody = innerFirst ? first : second;
            const auto outerBody = innerFirst ? second : first;
            const auto rotation = Transform::rotation({1, 0, 0}, .37);
            const auto outerX = std::nextafter(.3, 1.);
            flush.transform(outerBody, Transform::translation({outerX, 0, 0}) * rotation);
            flush.transform(innerBody, Transform::translation({.3, 0, 0}) * rotation *
                                           Transform::translation({0, .25, .25}));
            const auto result = pair(flush, first, second, contained);
            check(result.firstContainsSecond == !innerFirst &&
                      result.secondContainsFirst == innerFirst,
                  "Transformed flush containment direction");
            near(result.intersectionVolume, .125);
        }

        Document scales;
        const auto tiny = box(scales, {}, 1e-6);
        const auto tinyOverlap = box(scales, {.5e-6, 0, 0}, 1e-6);
        near(pair(scales, tiny, tinyOverlap, overlap).intersectionVolume, .5e-18, 1e-27);
        const auto wide = prism(scales, {{-900000, 0, 0}, {900000, 0, 0}, {900000, 1, 0},
                                         {-900000, 1, 0}});
        const auto aboveWide = box(scales, {0, 0, 1.25});
        near(pair(scales, wide, aboveWide, separated).distance, .25);
        const auto acrossWide = box(scales, {0, .25, .25});
        const auto oversized = pair(scales, wide, acrossWide, unknown);
        check(oversized.reason == "ambiguous_volume" && !oversized.distance &&
                  !oversized.intersectionVolume,
              "Boolean tolerance above the clearance precision ceiling");

        const auto outer = box(doc, {20, 0, 0}, 4);
        const auto cavity = box(doc, {21, 1, 1}, 2);
        const auto hollow = booleanBodies(doc, outer, cavity, BooleanOperation::Subtract, 0, false)
                                .parts.at(0).body;
        const auto inCavity = box(doc, {21.5, 1.5, 1.5}, 1);
        near(pair(doc, hollow, inCavity, separated).distance, .5);
        const auto crossesWall = box(doc, {20.5, 1.5, 1.5}, 1);
        near(pair(doc, hollow, crossesWall, overlap).intersectionVolume, .5);

        const auto triangleA = prism(doc, {{0, 0, 0}, {2, 0, 0}, {0, 2, 0}});
        const auto triangleB = prism(doc, {{2, 2, 0}, {2, .5, 0}, {.5, 2, 0}});
        near(pair(doc, triangleA, triangleB, separated).distance, .5 / std::sqrt(2.));
        const auto triangleTouch = prism(doc, {{2, 2, 0}, {2, 0, 0}, {0, 2, 0}});
        near(pair(doc, triangleA, triangleTouch, contact).distance, 0);
        Document features;
        const auto barelyCrossing = box(features, {1 - 1e-13, .2, .3});
        const auto flatBox = box(features);
        const auto unresolved = pair(features, flatBox, barelyCrossing, unknown);
        check(unresolved.reason == "ambiguous_volume" && !unresolved.distance &&
                  !unresolved.intersectionVolume,
              "An interior crossing cannot certify zero overlap");
        const auto distant = Transform::translation({900000, -900000, 900000});
        const auto leftTriangle = prism(features, {{0, 0, 0}, {2, 0, 0}, {0, 2, 0}});
        const auto rightTriangle = prism(features, {{2, 2, 0}, {2, 0, 0}, {0, 2, 0}});
        const auto placement = distant * Transform::rotation({0, 0, 1}, .37);
        features.transform(leftTriangle, placement);
        features.transform(rightTriangle, placement);
        near(pair(features, leftTriangle, rightTriangle, contact).distance, 0);

        const auto lowerRidge = prism(features, {{-1, -.5, 0}, {1, -.5, 0}, {1, .5, 0},
                                                 {-1, .5, 0}});
        const auto upperRidge = prism(features, {{-.5, -1, 0}, {.5, -1, 0}, {.5, 1, 0},
                                                 {-.5, 1, 0}});
        const auto diagonal = 1 / std::sqrt(2.);
        const auto angle = std::numbers::pi / 4;
        const Vec3 lowerShift{0, .5 * diagonal, -1.5 * diagonal};
        const Vec3 upperShift{-.5 * diagonal, 0, .125 + .5 * diagonal};
        features.transform(lowerRidge, distant * Transform::translation(lowerShift) *
                                           Transform::rotation({1, 0, 0}, angle));
        features.transform(upperRidge, distant * Transform::translation(upperShift) *
                                           Transform::rotation({0, 1, 0}, angle));
        near(pair(features, lowerRidge, upperRidge, separated).distance, .125);

        const auto open = doc.addFace({{{12, 0, 0}, {13, 0, 0}, {12, 1, 0}}});
        const auto unsupported = pair(doc, a, open, unknown);
        check(unsupported.reason == "unsupported_operand" &&
                  unsupported.secondIssue == "open_boundary" && !unsupported.distance &&
                  !unsupported.intersectionVolume,
              "Open boundaries must remain unknown even with distant boxes");
        check(pair(doc, a, gap, unknown, {0}).reason == "pair_budget", "Zero pair budget");
        check(pair(doc, a, gap, unknown, {1, 0}).reason == "triangle_budget", "Triangle budget");
        Document limits;
        const auto before = box(limits), overlapping = box(limits, {.5, 0, 0});
        const auto after = box(limits, {3, 0, 0});
        const auto budget = measureClearances(limits, std::array{before, overlapping, after},
                                              {3, 2 * 12 * 12});
        check(budget.pairsExamined == 3 && budget.triangleWorkUsed == 2 * 12 * 12 &&
                  budget.findings[0].reason == "triangle_budget" &&
                  budget.findings[1].classification == separated &&
                  budget.findings[2].classification == separated,
              "A refused expensive pair leaves work for cheaper pairs");
        std::vector<Vec3> manyCorners;
        for (int i = 0; i < 129; ++i) {
            const auto theta = i * 2 * std::numbers::pi / 129;
            manyCorners.push_back({20 + std::cos(theta), std::sin(theta), 0});
        }
        const auto overLimit = prism(limits, manyCorners);
        check(pair(limits, before, overLimit, unknown).secondIssue == "geometry_limit",
              "Oversized geometry remains unknown even at a distance");

        const auto prototype = box(doc, {}, .5);
        const auto component = createComponent(doc, prototype);
        const auto mirror = placeComponent(doc, component.definition,
                                           Transform::translation({.75, .25, .25}) *
                                               Transform::scaling({-1, 1, 1}));
        Id leaf{};
        for (const auto &[id, body] : doc.bodies())
            if (body->parent == mirror.instance && body->kind == BodyKind::Geometry)
                leaf = id;
        check(leaf && doc.worldTransform(leaf).determinant() < 0, "Mirrored geometry fixture");
        near(pair(doc, a, leaf, contained).intersectionVolume, .125);
        check(pair(doc, a, mirror.instance, unknown).secondIssue == "unsupported_body_kind",
              "Component containers require explicit geometry members");

        const auto saved = encodeContainer(doc);
        auto query = request(doc, {QString::number(open), QString::number(gap), QString::number(a)});
        query["pairBudget"] = 1;
        query["limit"] = 1;
        const auto first = data(inspectDocument(doc, query));
        check(first["total"] == 3 && first["pairsExamined"] == 1 && first["space"] == "world" &&
                  row(first)["classification"] == "separated" && row(first)["distance"] == .25,
              "Ordered paged clearance and known gap");
        auto next = query;
        next["cursor"] = first["nextCursor"];
        next["limit"] = 2;
        const auto rest = data(inspectDocument(doc, next));
        check(rest["items"].toArray().size() == 2 && rest["nextCursor"].isNull() &&
                  row(rest)["classification"] == "indeterminate" &&
                  row(rest)["reason"] == "pair_budget" && row(rest)["distance"].isNull(),
              "All exhausted pairs remain visible on subsequent pages");
        next["pairBudget"] = 2;
        rejects(doc, next, "INVALID_CURSOR");
        next["expectedRevision"] = QString::number(doc.revision() + 1);
        rejects(doc, next, "STALE_REVISION");
        rejects(doc, request(doc, {QString::number(a), QString::number(a)}), "INVALID_REQUEST");
        rejects(doc, request(doc, {QString::number(a), QString::number(doc.nextId())}), "NOT_FOUND");
        check(encodeContainer(doc) == saved, "Clearance is read-only");

        InspectionSession session;
        auto begin = query;
        for (const auto *key : {"bodies", "pairBudget", "limit"})
            begin.remove(key);
        begin["query"] = "snapshot.begin";
        const QJsonValue snapshot = session.execute(doc, begin)["snapshotId"];
#ifdef CLI_PATH
        auto frozen = doc;
#endif
        query["snapshotId"] = snapshot;
        check(data(session.execute(doc, query)) == first, "Snapshot clearance first page");
        box(doc, {40, 0, 0});
        query["cursor"] = first["nextCursor"];
        query["limit"] = 2;
        check(data(session.execute(doc, query)) == rest, "Snapshot clearance survives live edits");
        query.remove("cursor");
        query.remove("snapshotId");
        query["limit"] = 1;

#ifdef CLI_PATH
        QTemporaryDir temp;
        check(temp.isValid(), "Cannot create CLI fixture directory");
        const auto model = temp.filePath("solids.sketchyup");
        saveDocument(frozen, model);
        const auto reopened = loadDocument(model);
        query["expectedRevision"] = QString::number(reopened.revision());
        QFile arguments(temp.filePath("clearance.json"));
        check(arguments.open(QIODevice::WriteOnly), "Cannot write CLI query fixture");
        arguments.write(QJsonDocument(query).toJson());
        arguments.close();
        QProcess cli;
        cli.start(CLI_PATH, {"--input", model, "--inspect-file", arguments.fileName()});
        if (!cli.waitForFinished(15000) || cli.exitStatus() != QProcess::NormalExit ||
            cli.exitCode() != 0)
            throw std::runtime_error("CLI clearance failed: " +
                                     cli.readAllStandardError().toStdString());
        check(QJsonDocument::fromJson(cli.readAllStandardOutput()).object() ==
                  inspectDocument(reopened, query), "CLI and shared query differ");
#endif
        std::cout << "Clearance geometry, limits, pagination and CLI checks passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
