#include "automation/measurement_assertions.hpp"
#include "automation/commands.hpp"
#include "automation/inspection.hpp"
#include "automation/inspection_validation.hpp"
#include "core/clearance.hpp"
#include "core/entity_measure.hpp"
#include <QJsonDocument>
#include <algorithm>
#include <cmath>
#include <set>
namespace sketchy {
namespace {
[[noreturn]] void fail(const char *code, const QString &message) {
    throw InspectionError(code, message.toStdString());
}
QJsonArray point(Vec3 value) { return {value.x, value.y, value.z}; }
QString encoded(QJsonValue value) {
    const auto json = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(json.mid(1, json.size() - 2));
}
Id assertionTarget(const Document &candidate, const QJsonValue &value) {
    bool valid{};
    const auto target = value.toString().toULongLong(&valid);
    if (!valid || !target || !candidate.bodies().contains(target))
        fail("ASSERTION_TARGET", "Assertion target must exist in the final batch candidate");
    return target;
}
QJsonObject evaluateClearance(const Document &candidate, QJsonObject request,
                              const std::vector<Id> &bodies, ClearanceLimits &remaining) {
    const auto budget = size_t(request["pairBudget"].toInt(clearancePairLimit));
    const auto report = measureClearances(
        candidate, bodies, {std::min(budget, remaining.pairs), remaining.triangleWork});
    remaining.pairs -= report.pairsExamined;
    remaining.triangleWork -= report.triangleWorkUsed;
    const auto minimum = request["minimumDistance"].toDouble();
    QJsonArray pairs;
    for (const auto &finding : report.findings) {
        const auto validation = validateClearance(finding, minimum);
        QJsonObject pair{{"first", QString::number(finding.first)},
                         {"second", QString::number(finding.second)},
                         {"classification", clearanceClassName(finding.classification)},
                         {"distance", finding.distance ? QJsonValue(*finding.distance) : QJsonValue()}};
        if (validation == ClearanceValidation::Indeterminate) {
            pair["reason"] = QString::fromStdString(finding.reason);
            if (!finding.firstIssue.empty())
                pair["firstIssue"] = QString::fromStdString(finding.firstIssue);
            if (!finding.secondIssue.empty())
                pair["secondIssue"] = QString::fromStdString(finding.secondIssue);
            throw InspectionError("MEASUREMENT_UNAVAILABLE", "Clearance could not be determined",
                                  pair);
        }
        if (validation == ClearanceValidation::Insufficient) {
            pair["minimumDistance"] = minimum;
            throw InspectionError("ASSERTION_FAILED", "Solids do not meet the required clearance",
                                  pair);
        }
        pairs.append(pair);
    }
    request.remove("command");
    request["actual"] = pairs;
    request["unit"] = "m";
    request["space"] = "world";
    request["passed"] = true;
    request["evaluation"] = "final_batch";
    return request;
}
} // namespace
QJsonObject measurementAssertionCapabilities() {
    return {
        {"evaluation", "final private batch candidate before publication"},
        {"scope", "whole body with descendants, including hidden and locked geometry"},
        {"volume", "one validated material solid, subtracting inward cavities; no inferred sums"},
        {"comparison", "absolute tolerance in SI units; bounds compare each axis"},
        {"maximumAssertions", int(maxMeasurementAssertions)},
        {"maximumTargets", int(maxAssertionTargets)},
        {"aggregateRecords", int(maxAssertionRecords)},
        {"aggregateVertices", int(maxAssertionVertices)},
        {"aggregateEdges", int(maxAssertionEdges)},
        {"aggregateFaces", int(maxAssertionFaces)},
        {"aggregateLoopCorners", int(maxAssertionCorners)}};
}
QJsonArray evaluateMeasurementAssertions(const Document &candidate, const QJsonArray &assertions) {
    if (assertions.isEmpty())
        return {};
    if (size_t(assertions.size()) > maxMeasurementAssertions)
        fail("ASSERTION_LIMIT", "A batch admits at most 32 measurement assertions");
    const auto measurementSchema = commandDescription("assert.measurement")["parameters"].toObject();
    const auto clearanceSchema =
        commandDescription(clearanceAssertionCommand)["parameters"].toObject();
    std::set<Id> targets, measurementTargets;
    std::map<qsizetype, std::vector<Id>> clearanceTargets;
    for (qsizetype index = 0; index < assertions.size(); ++index) {
        const auto request = assertions[index].toObject();
        if (request["command"] == clearanceAssertionCommand) {
            inspection_detail::validateParameters(request, clearanceSchema);
            std::set<Id> bodies;
            for (const auto &value : request["bodies"].toArray())
                if (!bodies.insert(assertionTarget(candidate, value)).second)
                    fail("INVALID_REQUEST", "Clearance body IDs must be distinct");
            targets.insert(bodies.begin(), bodies.end());
            clearanceTargets.emplace(index, std::vector<Id>(bodies.begin(), bodies.end()));
            continue;
        }
        inspection_detail::validateParameters(request, measurementSchema);
        bool valid{};
        const auto target = request["body"].toString().toULongLong(&valid);
        if (!valid || !target || !candidate.bodies().contains(target))
            throw MeasurementAssertionError(
                "ASSERTION_TARGET", "Assertion target must exist in the final batch candidate",
                index, "/body");
        const auto metric = request["metric"].toString();
        const bool vector = metric == "dimensions" || metric == "minimum" || metric == "maximum";
        if (request["expected"].isArray() != vector)
            throw MeasurementAssertionError(
                "INVALID_REQUEST", "Bounds assertions require three numbers; other metrics require one",
                index, "/expected");
        targets.insert(target);
        measurementTargets.insert(target);
    }
    if (targets.size() > maxAssertionTargets)
        fail("ASSERTION_LIMIT", "A batch admits at most 16 distinct assertion bodies");
    // Charge overlapping target hierarchies once before doing any measurement.
    // The per-solid manifold/intersection analysis retains its own stricter work budget.
    std::map<Id, std::vector<Id>> children;
    if (!measurementTargets.empty())
        for (const auto &[id, body] : candidate.bodies())
            children[body->parent].push_back(id);
    std::set<Id> charged;
    std::vector<Id> pending(measurementTargets.begin(), measurementTargets.end());
    size_t vertices{}, edges{}, faces{}, corners{};
    while (!pending.empty()) {
        const auto id = pending.back();
        pending.pop_back();
        if (!charged.insert(id).second)
            continue;
        const auto &body = *candidate.bodies().at(id);
        vertices += body.surface.vertices.size();
        edges += body.topology.edges.size();
        faces += body.surface.faces.size();
        for (const auto &[face, record] : body.surface.faces)
            for (const auto &loop : record.loops)
                corners += loop.size();
        if (charged.size() > maxAssertionRecords || vertices > maxAssertionVertices ||
            edges > maxAssertionEdges || faces > maxAssertionFaces || corners > maxAssertionCorners)
            fail("ASSERTION_LIMIT", "Assertion targets exceed the aggregate geometry work budget");
        const auto &descendants = children[id];
        pending.insert(pending.end(), descendants.begin(), descendants.end());
    }
    std::map<Id, EntityMeasures> measured;
    for (const auto target : measurementTargets)
        measured.emplace(target, measureEntity(candidate, {target, SelectionKind::Body, 0}));
    QJsonArray result;
    ClearanceLimits remaining;
    for (qsizetype index = 0; index < assertions.size(); ++index) {
        const auto request = assertions[index].toObject();
        if (const auto clearance = clearanceTargets.find(index); clearance != clearanceTargets.end()) {
            result.append(evaluateClearance(candidate, request, clearance->second, remaining));
            continue;
        }
        const auto target = request["body"].toString().toULongLong();
        const auto &entity = measured.at(target);
        const auto &frame = request["space"] == "world" ? entity.world : entity.local;
        const auto metric = request["metric"].toString();
        QJsonValue actual;
        QString unit = "m";
        if (metric == "volume") {
            if (!frame.volume)
                throw MeasurementAssertionError(
                    "MEASUREMENT_UNAVAILABLE",
                    "Volume assertion requires a validated single material solid; status: " +
                        QString::fromStdString(entity.solid.status),
                    index, "/metric");
            actual = *frame.volume;
            unit = "m3";
        } else if (metric == "area") {
            actual = frame.area;
            unit = "m2";
        } else if (metric == "length") {
            if (frame.infiniteLength)
                throw MeasurementAssertionError(
                    "MEASUREMENT_UNAVAILABLE", "Length assertion requires a finite measurement",
                    index, "/metric");
            actual = frame.length;
        } else {
            if (!frame.bounds)
                throw MeasurementAssertionError(
                    "MEASUREMENT_UNAVAILABLE", "Bounds assertion requires finite geometry",
                    index, "/metric");
            actual = point(metric == "dimensions" ? frame.bounds->dimensions()
                           : metric == "minimum"  ? frame.bounds->low
                                                  : frame.bounds->high);
        }
        const auto expected = request["expected"];
        const auto tolerance = request["tolerance"].toDouble();
        auto agrees = [&](QJsonValue a, QJsonValue b) {
            return a.isDouble() && b.isDouble() && std::isfinite(a.toDouble()) &&
                   std::abs(a.toDouble() - b.toDouble()) <= tolerance;
        };
        bool passed = true;
        if (actual.isArray()) {
            const auto a = actual.toArray(), b = expected.toArray();
            for (int axis = 0; axis < 3; ++axis)
                passed &= agrees(a[axis], b[axis]);
        } else
            passed = agrees(actual, expected);
        if (!passed)
            throw MeasurementAssertionError(
                "ASSERTION_FAILED",
                "Body " + request["body"].toString() + " " + metric + " in " +
                    request["space"].toString() + " coordinates: measured " + encoded(actual) +
                    ", expected " + encoded(expected) + " within " +
                    QString::number(tolerance, 'g', 17) + " " + unit,
                index, "/expected",
                {{"actual", actual}, {"expected", expected}, {"tolerance", tolerance},
                 {"unit", unit}, {"space", request["space"]}});
        auto report = request;
        report.remove("command");
        report["actual"] = actual;
        report["unit"] = unit;
        report["passed"] = true;
        report["evaluation"] = "final_batch";
        if (metric == "volume")
            report["solidStatus"] = QString::fromStdString(entity.solid.status);
        result.append(report);
    }
    return result;
}
} // namespace sketchy
