// R136 offline candidate tasks. Scripted replies use the provider protocol; fixture
// identities are reserved for the independent engine checks.
#include "automation/model_recipes.hpp"
#include "automation/native_assistant_session.hpp"
#include "automation/report_commands.hpp"
#include "component_parameter_fixture.hpp"
#include "core/entity_measure.hpp"
#include "io/document_io.hpp"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>

using namespace sketchy;

namespace {
void check(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

void near(double actual, double expected, double tolerance, const char *message) {
    check(std::abs(actual - expected) < tolerance, message);
}

QByteArray compact(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QJsonObject frozenFixture(const QString &path) {
    QFile file(path);
    check(file.open(QIODevice::ReadOnly), "Open the frozen v7 supplemental fixture");
    const auto bytes = file.readAll();
    check(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() ==
              "1318d64d3a284b5f8a6bf9a5b626794aaae685adf18789a0b2da57b84fcecaae",
          "The supplemental prompts, grants and model inputs match the pinned fixture");
    const auto fixture = QJsonDocument::fromJson(bytes).object();
    check(fixture["corpusVersion"] == 7 && fixture["supplementsCorpusVersion"] == 6 &&
              fixture["provider"] == "deterministic-offline" && fixture["toolMode"] == "CompactV1",
          "The fixture identifies the offline CompactV1 supplement");
    return fixture;
}

QStringList strings(const QJsonValue &value) {
    QStringList result;
    for (const auto &entry : value.toArray())
        result.append(entry.toString());
    return result;
}

AssistantTask::Options taskOptions(const QJsonObject &scenario) {
    const auto grants = scenario["grants"].toObject();
    AssistantTask::Options options;
    options.prompt = scenario["prompt"].toString();
    options.provider = "deterministic-offline";
    options.model = "candidate-v7-supplement";
    options.toolMode = AssistantTask::ToolMode::CompactV1;
    options.allowedCommands = strings(grants["commands"]);
    options.allowedQueries = strings(grants["queries"]);
    options.allowReportRead = grants["allowReportRead"].toBool();
    options.allowPlacementParameterOverrides = grants["allowPlacementParameterOverrides"].toBool();
    options.limits.turns = 32;
    return options;
}

QJsonObject modelContent(const Document &doc) {
    auto value = QJsonDocument::fromJson(encodeDocument(doc)).object();
    value.remove("revision");
    static const QRegularExpression floor("^next[A-Za-z]*Id$");
    for (const auto &key : value.keys())
        if (floor.match(key).hasMatch())
            value.remove(key);
    return value;
}

struct Driver {
    const QJsonObject state;
    const AssistantBackend native;
    QStringList dispatched;
    AssistantTask task;
    int calls{};

    Driver(NativeAssistantSession &session, const AssistantTask::Options &options)
        : state(session.state()), native(session.backend(options)),
          task(AssistantBackend{[this](const QJsonObject &request) {
                                    dispatched.append(request.value("query").toString(
                                        request.value("operation").toString()));
                                    return native.call(request);
                                },
                                native.state},
               options, [] { return AssistantTask::Clock::time_point{}; }) {}

    static bool hasTool(const QJsonObject &request, const QString &name) {
        for (const auto &entry : request["tools"].toArray())
            if (entry.toObject()["name"] == name)
                return true;
        return false;
    }

    QJsonObject send(const QString &name, const QJsonObject &arguments, bool error = false) {
        const auto request = task.nextRequest();
        check(bool(request), "A provider turn is available for " + name.toStdString());
        for (const auto *denied : {"report.schedule", "catalog.list", "catalog.library",
                                   "component_parameters.evaluate", "transaction.commit",
                                   "document.save"})
            check(!hasTool(*request, denied),
                  std::string("Provider surface excludes ") + denied);
        if (!error)
            check(hasTool(*request, name), "Tool was advertised for " + name.toStdString());

        const auto id = QString::number(++calls);
        AssistantReply reply;
        reply.calls.push_back({id, name, arguments, {}});
        reply.inputTokens = 10;
        reply.outputTokens = 5;
        check(task.accept(request->value("attemptId").toString(), reply),
              "Accept the scripted provider turn for " + name.toStdString());
        const auto message = task.transcript().last().toObject();
        const auto result = message["data"].toObject();
        check(message["role"] == "tool" && message["callId"] == id &&
                  message["isError"].toBool() == error,
              name.toStdString() + " produced an unexpected receipt: " +
                  compact(message).toStdString());
        return message;
    }

    QJsonObject tool(const QString &name, const QJsonObject &arguments) {
        return send(name, arguments)["data"].toObject();
    }

    void refused(const QString &name, const QJsonObject &arguments, bool reachesEngine = false,
                 const QString &code = {}) {
        const auto before = dispatched.size();
        const auto response = send(name, arguments, true)["data"].toObject();
        check(dispatched.size() == before + (reachesEngine ? 1 : 0),
              "Refusal dispatched at the wrong boundary for " + name.toStdString());
        check(code.isEmpty() ? (response["code"] == "UNSUPPORTED_CAPABILITY" ||
                                response["code"] == "INVALID_REQUEST")
                             : response["code"] == code,
              "Unexpected refusal for " + name.toStdString() + ": " +
                  compact(response).toStdString());
    }

    QJsonObject queryRequest(const QString &name, QJsonObject args = {}) const {
        args["apiVersion"] = 1;
        args["documentId"] = state["documentId"];
        args["expectedRevision"] = state["revision"];
        args["query"] = name;
        return args;
    }

    QJsonObject opRequest(const QString &name, QJsonObject args = {}) const {
        args["apiVersion"] = 1;
        args["documentId"] = state["documentId"];
        args["operation"] = name;
        return args;
    }

    QJsonObject query(const QString &name, QJsonObject args = {}) {
        const auto result = tool(name, queryRequest(name, args));
        check(result["query"] == name && result["revision"] == state["revision"] &&
                  result["documentId"] == state["documentId"] && result["data"].isObject(),
              "Inspection returns stamped data for " + name.toStdString());
        return result["data"].toObject();
    }

    void discoverAndLoad(const QString &term, const QString &match, const QJsonValue &groups) {
        const auto before = dispatched.size();
        const auto discovered = tool("assistant.search_tools", {{"text", term}});
        for (const auto &group : groups.toArray())
            check(discovered["groups"].toArray().contains(group), "Discover the granted group");
        bool found = false;
        for (const auto &entry : discovered["matches"].toArray())
            found |= entry.toObject()["name"] == match && !entry.toObject()["loaded"].toBool();
        check(found, "Discover an unloaded granted capability");
        const auto loaded = tool("assistant.load_tool_groups", {{"groups", groups}});
        check(loaded["loadedGroups"] == groups && dispatched.size() == before,
              "Group discovery and loading stay inside the AssistantTask");
    }

    QString begin() {
        const auto request = opRequest("transaction.begin", {{"expectedRevision", state["revision"]}});
        const auto draft = tool("transaction.begin", request)["transactionId"].toString();
        check(!draft.isEmpty(), "Begin returns an owned draft");
        return draft;
    }

    QJsonObject appendRequest(const QString &draft, const QString &operationId, int version,
                              const QJsonArray &commands) const {
        return opRequest("transaction.apply", {{"transactionId", draft},
                                               {"expectedVersion", version},
                                               {"operationId", operationId},
                                               {"commands", commands}});
    }

    QJsonObject append(const QString &draft, const QString &operationId, int version,
                       const QJsonObject &command) {
        const auto request = appendRequest(draft, operationId, version, {command});
        const auto result = tool("transaction.apply", request);
        check(result["currentVersion"] == version + 1, "Accepted command advances the draft once");
        return result;
    }

    void seal(const QString &draft) {
        tool("transaction.preview",
             opRequest("transaction.preview", {{"transactionId", draft}, {"expectedVersion", 1}}));
        check(task.phase() == AssistantTask::Phase::PreviewReady && !task.nextRequest(),
              "Sealing stops provider turns and waits for host review");
        check(!dispatched.contains("transaction.commit") && !dispatched.contains("document.save"),
              "Provider turns never reach commit or save");
        const auto result = task.result();
        const auto bytes = result["toolBytesPerTurn"].toArray();
        qint64 total = 0;
        for (const auto &size : bytes)
            total += size.toInteger();
        check(result["toolSurfaceVersion"] == "compact-v1" && bytes.size() == calls &&
                  total > 0 && result["cumulativeToolBytes"].toInteger() == total,
              "Compact tool bytes are recorded for each scripted provider turn");
    }

    QJsonArray entities(QJsonObject filters) {
        const auto result = query("entities.query", filters);
        const auto items = result["items"].toArray();
        check(result["total"] == items.size(), "Candidate inspection fits in one page");
        return items;
    }

    QJsonObject measure(const QJsonValue &ref) {
        return query("measure.entity", {{"target", ref}, {"space", "world"}});
    }

    QJsonObject proposedMeasure(const QString &draft, const QJsonValue &revision,
                                const QJsonValue &ref) {
        auto query = queryRequest("measure.entity", {{"target", ref}, {"space", "local"}});
        query["expectedRevision"] = revision;
        const auto result = tool(
            "transaction.inspect",
            opRequest("transaction.inspect", {{"transactionId", draft}, {"request", query}}));
        check(result["data"].isObject() && result["revision"] == revision,
              "Private measurements are stamped with the proposed revision");
        return result["data"].toObject();
    }
};

QJsonObject only(const QJsonArray &items, const char *message) {
    check(items.size() == 1, message);
    return items.at(0).toObject();
}

Vec3 vector(const QJsonValue &value) {
    const auto point = value.toArray();
    check(point.size() == 3 && point.at(0).isDouble() && point.at(1).isDouble() &&
              point.at(2).isDouble(), "A measured point has three numeric coordinates");
    return {point.at(0).toDouble(), point.at(1).toDouble(), point.at(2).toDouble()};
}

double projection(const QJsonObject &measure, Vec3 direction) {
    const auto bounds = measure["bounds"].toObject();
    return dot((vector(bounds["minimum"]) + vector(bounds["maximum"])) * .5, direction);
}

struct MeasuredPair {
    QJsonObject left, right;
};

MeasuredPair measurePair(Driver &driver, const QJsonArray &items, Vec3 right, double tolerance) {
    check(items.size() == 2, "Two placements are available to the provider");
    const auto a = driver.measure(items.at(0).toObject()["ref"]);
    const auto b = driver.measure(items.at(1).toObject()["ref"]);
    const auto pa = projection(a, right), pb = projection(b, right);
    check(std::abs(pa - pb) > tolerance, "The measured placements have distinct front-view positions");
    return pa < pb ? MeasuredPair{a, b} : MeasuredPair{b, a};
}

EntityMeasures measure(const Document &doc, Id body) {
    const auto result = measureEntity(doc, {body, SelectionKind::Body, 0});
    check(bool(result.local.bounds), "The engine measured the placement bounds");
    return result;
}

void preservedPlacement(const Document &before, const Document &after, Id id) {
    const auto &instance = *before.instances().at(id);
    check(instance == *after.instances().at(id) &&
              *before.bodies().at(id) == *after.bodies().at(id),
          "The sibling placement record and instance are unchanged");
    for (const auto &[member, body] : instance.members)
        check(*before.bodies().at(body) == *after.bodies().at(body),
              "The sibling's materialized members are unchanged");
}

void applyAndCheckHistory(Driver &driver, Document &doc, const Document &before,
                          const Document &preview, const QString &path) {
    const auto revision = doc.revision();
    const auto history = doc.history().total;
    check(revision == before.revision() && modelContent(doc) == modelContent(before) && !doc.dirty(),
          "Provider preview leaves the live model, revision and saved state unchanged");
    check(!QFile::exists(path), "Provider has not created the trusted save destination");
    const auto expected = modelContent(preview);

    driver.task.apply();
    check(driver.task.phase() == AssistantTask::Phase::Completed &&
              driver.task.result()["applied"] == true && doc.revision() == revision + 1 &&
              doc.history().total == history + 1 && modelContent(doc) == expected,
          "Host Apply publishes just the reviewed native edit in one history entry");
    check(driver.dispatched.count("transaction.commit") == 1 &&
              !driver.dispatched.contains("document.save") && !QFile::exists(path),
          "Host Apply commits once and has no save effect");
    const auto page = doc.history(history, 1);
    check(page.entries.size() == 1 && page.entries.front().metadata.assistant,
          "The single native undo entry records assistant provenance");

    doc.undo();
    check(doc.revision() == revision + 2 && doc.history().position == history &&
              modelContent(doc) == modelContent(before),
          "Native Undo restores the complete starting model");
    doc.redo();
    check(doc.revision() == revision + 3 && doc.history().position == history + 1 &&
              modelContent(doc) == expected,
          "Native Redo restores the complete reviewed model");

    saveDocument(doc, path);
    const auto reopened = loadDocument(path);
    check(reopened.identity() == doc.identity() && reopened.revision() == doc.revision() &&
              modelContent(reopened) == expected,
          "A trusted native save and fresh reload preserve the completed proposal");
}

struct CabinetPair {
    Document doc;
    Id west{}, east{}, definition{};
};

CabinetPair makeCabinets(const QJsonObject &fixture) {
    using namespace parameter_fixture;
    CabinetPair result;
    auto &doc = result.doc;
    const auto width = fixture["width"].toDouble();
    const auto depth = fixture["depth"].toDouble();
    const auto height = fixture["height"].toDouble();
    const auto thickness = fixture["panelThickness"].toDouble();
    const auto shelfZ = fixture["firstShelfElevation"].toDouble();
    const auto shelf = box(doc, {thickness, 0, shelfZ},
                           {width - thickness, depth - thickness, shelfZ + thickness}, "Shelf");
    const auto west = createGroup(
        doc, {shelf,
              box(doc, {0, 0, 0}, {thickness, depth, height}, "Left side"),
              box(doc, {width - thickness, 0, 0}, {width, depth, height}, "Right side"),
              box(doc, {thickness, 0, 0}, {width - thickness, depth - thickness, thickness},
                  "Bottom"),
              box(doc, {thickness, 0, height - thickness},
                  {width - thickness, depth - thickness, height}, "Top"),
              box(doc, {thickness, depth - thickness, 0},
                  {width - thickness, depth, height}, "Back")},
        fixture["name"].toString().toStdString());
    const auto created = createComponent(doc, west, fixture["name"].toString().toStdString());
    result.west = created.instance;
    result.definition = created.definition;
    const auto member = doc.instances().at(result.west)->members;
    const auto shelfMember = std::find_if(member.begin(), member.end(),
                                         [shelf](const auto &entry) { return entry.second == shelf; });
    check(shelfMember != member.end(), "Cabinet definition contains the shelf template");
    defineComponentParameter(
        doc, result.definition,
        parameter("shelves", "Shelves", ParameterType::Count, ComponentParameterMode::Input,
                  std::to_string(fixture["defaultShelves"].toInt()), 1, 4, 1));
    auto repeat = driver(ComponentDriverKind::Repeat, shelfMember->first, "shelves", ComponentAxis::Z);
    repeat.maxCount = 4;
    repeat.spacing = (QString::number(fixture["shelfSpacing"].toDouble()) + " m").toStdString();
    driveComponent(doc, result.definition, 0, repeat);
    result.east = placeComponent(doc, result.definition,
                                Transform::translation({fixture["eastOffset"].toDouble(), 0, 0}))
                      .instance;
    renameEntity(doc, result.east, fixture["name"].toString().toStdString());
    check(fixture["lockedPlacement"] == "west", "The frozen west cabinet is the lock control");
    setEntityState(doc, result.west, {}, true);
    doc.markSaved();
    return result;
}

QJsonObject shelfValue(const QJsonObject &values) {
    return only(values["values"].toArray(), "The cabinet has one shelf count parameter");
}

QJsonObject overrideShelves(const QJsonValue &reference, int shelves) {
    return {{"command", "component_parameter.override"},
            {"body", reference.toObject()["body"]},
            {"values", QJsonObject{{"shelves", shelves}}}};
}

void cabinetScenario(const QJsonObject &scenario, double tolerance) {
    const auto fixture = scenario["fixture"].toObject();
    auto [doc, west, east, definition] = makeCabinets(fixture);
    const auto before = doc.readSnapshot();
    const auto startingHistory = doc.history().total;
    const auto initial = fixture["defaultShelves"].toInt();
    const auto requested = fixture["requestedShelves"].toInt();
    const auto westBefore = measure(doc, west);
    const auto eastBefore = measure(doc, east);
    check(persistentlyLocked(doc, west) && !persistentlyLocked(doc, east),
          "Exactly the sibling cabinet is locked");
    near(westBefore.local.area, eastBefore.local.area, tolerance, "Cabinets start at equal area");
    near(eastBefore.local.bounds->dimensions().x, fixture["width"].toDouble(), tolerance,
         "The two cabinets start with the frozen outside width");

    QTemporaryDir files;
    check(files.isValid(), "Create private cabinet outcome and save paths");
    NativeAssistantSession native(doc, files.filePath("outcomes"));
    Driver driver(native, taskOptions(scenario));
    const QJsonObject reportArgs{{"request", QJsonObject{{"metrics", "all"}, {"precision", "full"}}}};
    driver.refused("report.run", driver.queryRequest("report.run", reportArgs));
    driver.discoverAndLoad("report.run", "report.run", scenario["grants"].toObject()["groups"]);
    const ReportRequest reportRequest;
    const auto data = driver.query("report.run", reportArgs);
    check(data == reportDescription(doc, reportRequest, nullptr),
          "Assistant report matches all counts, area, volume and stamp rows from the report engine");
    const QJsonObject selectionArgs{
        {"request", QJsonObject{{"filters", QJsonObject{{"selection", true}}}}}};
    driver.refused("report.run", driver.queryRequest("report.run", selectionArgs));

    const auto schedule = [&](QString action, QJsonObject args = {}) {
        args["action"] = action;
        args["name"] = "R136 offline cabinet schedule";
        driver.refused("report.schedule", driver.opRequest("report.schedule", args));
    };
    schedule("save", reportArgs);
    schedule("update", reportArgs);
    schedule("delete");
    schedule("rename", {{"newName", "Renamed offline cabinet schedule"}});
    driver.refused("transaction.commit",
                   driver.opRequest("transaction.commit", {{"requestId", "cabinet"},
                                                             {"payloadHash", QString(64, '0')}}));
    driver.refused("document.save", driver.opRequest("document.save"));
    driver.refused("catalog.list", driver.queryRequest("catalog.list"));

    const auto items = driver.entities({{"nameContains", fixture["name"]}, {"kind", "component"}});
    check(items.size() == 2, "Discover both same-named cabinet placements without fixture IDs");
    const auto definitionRef = items.at(0).toObject().value("definition");
    check(definitionRef.isString() && items.at(1).toObject()["definition"] == definitionRef,
          "Both discovered cabinets share one configurable definition");
    const auto pair = measurePair(driver, items, {1, 0, 0}, tolerance);
    const auto westRef = pair.left["target"].toObject();
    const auto eastRef = pair.right["target"].toObject();

    const auto description =
        driver.query("component_parameters.describe", {{"definition", definitionRef}});
    const auto described = only(description["parameters"].toArray(), "Discover the shelf input");
    check(described["name"] == "shelves" && described["defaultValue"] == initial &&
              description["placements"] == 2 && description["overriddenPlacements"] == 0,
          "The shared cabinet definition starts at one default shelf");
    for (const auto &ref : {westRef, eastRef}) {
        const auto value = shelfValue(
            driver.query("component_parameters.values", {{"body", ref["body"]}}));
        check(value["name"] == "shelves" && value["source"] == "default" &&
                  value["value"] == initial,
              "The provider reads both placements at the default shelf count");
    }
    driver.refused("component_parameters.evaluate",
                   driver.queryRequest("component_parameters.evaluate",
                                       {{"definition", definitionRef}}));

    const auto draft = driver.begin();
    const auto eastOverride = overrideShelves(eastRef, requested);
    const auto westOverride = overrideShelves(westRef, requested);
    for (const auto &command :
         {QJsonObject{{"command", "component_parameter.reset"},
                      {"body", eastRef["body"]}, {"all", true}},
          QJsonObject{{"command", "component_parameter.promote"}, {"body", eastRef["body"]}},
          QJsonObject{{"command", "component_parameter.update"}, {"definition", definitionRef},
                      {"name", "shelves"}, {"expression", QString::number(requested)}}})
        driver.refused("transaction.apply", driver.appendRequest(draft, "denied-command", 0, {command}));
    driver.refused("transaction.apply",
                   driver.appendRequest(draft, "locked-override", 0, {westOverride}), true,
                   "LOCKED_ENTITY");
    driver.refused("transaction.apply",
                   driver.appendRequest(draft, "two-overrides", 0, {eastOverride, eastOverride}));
    check(doc.history().total == startingHistory && doc.revision() == before.revision() &&
              modelContent(doc) == modelContent(before),
          "Denied queries and edits leave the live cabinet model unchanged");

    const auto accepted = driver.append(draft, "east-override", 0, eastOverride);
    const auto replay = driver.tool("transaction.apply",
                                    driver.appendRequest(draft, "east-override", 0, {eastOverride}));
    check(replay["replayed"] == true && replay["currentVersion"] == 1,
          "Exact replay of the accepted override leaves the stage version unchanged");
    driver.refused("transaction.apply",
                   driver.appendRequest(draft, "second-override", 1, {eastOverride}));

    auto stagedQuery = driver.queryRequest("report.run", selectionArgs);
    stagedQuery["expectedRevision"] = accepted["proposedRevision"];
    driver.refused("transaction.inspect", driver.opRequest("transaction.inspect",
                   {{"transactionId", draft}, {"request", stagedQuery}}));
    const auto writtenWest = driver.proposedMeasure(draft, accepted["proposedRevision"], westRef);
    const auto writtenEast = driver.proposedMeasure(draft, accepted["proposedRevision"], eastRef);
    driver.seal(draft);

    const auto pinned = native.previewEdit(driver.task.result()["preview"].toObject());
    const auto &preview = pinned->snapshot();
    const auto eastAfter = measure(preview, east);
    const auto westAfter = measure(preview, west);
    const auto extra = requested - initial;
    const auto thickness = fixture["panelThickness"].toDouble();
    const auto shelfWidth = fixture["width"].toDouble() - 2 * thickness;
    const auto shelfDepth = fixture["depth"].toDouble() - thickness;
    const auto shelfArea = 2 * (shelfWidth * shelfDepth + thickness * (shelfWidth + shelfDepth));
    near(writtenWest["area"].toDouble(), westAfter.local.area, tolerance,
         "The provider's proposed west measurement matches the preview");
    near(writtenEast["area"].toDouble(), eastAfter.local.area, tolerance,
         "The provider's proposed east measurement matches the preview");
    near(eastAfter.local.area - eastBefore.local.area, extra * shelfArea, tolerance,
         "The east placement gains the measured surface area of two shelves");
    near(westAfter.local.area, westBefore.local.area, tolerance, "The west placement area is unchanged");
    check(eastAfter.records == eastBefore.records + size_t(extra) &&
              eastAfter.local.bounds->dimensions() == eastBefore.local.bounds->dimensions(),
          "Only the east cabinet gains shelf geometry and its outside dimensions are unchanged");
    preservedPlacement(before, preview, west);
    check(preview.definitions() == before.definitions() &&
              preview.instances().at(east)->definition == definition &&
              preview.instances().at(east)->overrides ==
                  ComponentOverrides{{"shelves", parameter_fixture::count(requested)}},
          "Only the east placement owns the override and the shared definition is intact");

    const auto startReport = runReport(before, reportRequest);
    const auto finishReport = runReport(preview, reportRequest);
    check(startReport.counts.size() == 1 && finishReport.counts.size() == 1 &&
              startReport.volumes.size() == 1 && finishReport.volumes.size() == 1,
          "Both engine reports contain an All totals row");
    check(startReport.counts.front().instances == 2 && startReport.counts.front().definitions == 1 &&
              finishReport.counts.front().contexts - startReport.counts.front().contexts == size_t(extra),
          "The report counts two shared placements and precisely two added contexts");
    near(finishReport.volumes.front().volume - startReport.volumes.front().volume,
         extra * shelfWidth * shelfDepth * thickness, tolerance,
         "The report volume increases by exactly two shelf panels");

    applyAndCheckHistory(driver, doc, before, preview, files.filePath("reviewed-cabinets.sketchyup"));
}

struct NestedRoom {
    Document doc;
    Id target{}, sibling{}, wall{}, decoy{};
};

NestedRoom makeRoom(const QJsonObject &fixture, const QJsonObject &variant) {
    NestedRoom result;
    auto &doc = result.doc;
    const auto marker = [&] {
        return doc.addFace({{{-1, -1, 0}, {0, -1, 0}, {-1, 0, 0}}}, "Allocator marker");
    };
    for (int i = 0; i < variant["allocationPadding"].toInt(); ++i)
        doc.erase(marker());

    const auto created = executeBatch(
        doc, {{"apiVersion", 1},
              {"documentId", QString::fromStdString(doc.identity())},
              {"expectedRevision", QString::number(doc.revision())},
              {"commands", QJsonArray{QJsonObject{{"command", "assembly.room"}}}}});
    const auto room = only(created["recipeOperations"].toArray(), "One authored room was created");
    const auto windows = room["windows"].toArray();
    check(windows.size() == 2, "The authored room has two windows");
    result.target = windows.at(0).toObject()["body"].toString().toULongLong();
    result.sibling = windows.at(1).toObject()["body"].toString().toULongLong();
    result.wall = room["wall"].toString().toULongLong();
    const auto roomId = room["room"].toString().toULongLong();
    check(result.target && result.sibling && result.wall && roomId, "Capture fixture lineage");
    const auto roomName = fixture["roomName"].toString().toStdString();
    const auto windowName = fixture["windowName"].toString().toStdString();
    renameEntity(doc, roomId, roomName);
    renameEntity(doc, result.target, windowName);
    renameEntity(doc, result.sibling, windowName);
    auto metadata = doc.bodies().at(result.sibling)->properties;
    metadata[fixture["untrustedProperty"].toString().toStdString()] =
        fixture["untrustedText"].toString().toStdString();
    setEntityProperties(doc, result.sibling, std::move(metadata));

    const auto enclosure =
        createGroup(doc, {roomId}, fixture["enclosureName"].toString().toStdString());
    const auto wing = createGroup(doc, {enclosure}, fixture["wingName"].toString().toStdString());
    doc.transform(wing, Transform::translation({20, 60, 0}) *
                           Transform::rotation({0, 0, 1}, variant["quarterTurn"].toInt() *
                                                            std::numbers::pi / 2));
    result.decoy = createGroup(doc, {marker()}, roomName);
    setEntityProperties(doc, result.decoy, {{"recipe.kind", std::string("room")}});
    doc.markSaved();
    return result;
}

void windowDimensions(const EntityMeasures &window, const QJsonObject &fixture, double width,
                      double tolerance) {
    const auto dimensions = window.local.bounds->dimensions();
    near(dimensions.x, width, tolerance, "Measured window outer width");
    near(dimensions.y, fixture["depth"].toDouble(), tolerance, "Measured window frame depth");
    near(dimensions.z, fixture["height"].toDouble(), tolerance, "Measured window height");
    near(window.local.bounds->low.z + window.worldOrigin.z, fixture["sill"].toDouble(), tolerance,
         "Measured window sill elevation");
}

void nestedScenario(const QJsonObject &scenario, const QJsonObject &variant, double tolerance) {
    const auto fixture = scenario["fixture"].toObject();
    auto [doc, target, sibling, wall, decoy] = makeRoom(fixture, variant);
    const auto before = doc.readSnapshot();
    const auto original = fixture["originalWidth"].toDouble();
    const auto requested = fixture["requestedWidth"].toDouble();
    const auto targetBefore = measure(doc, target);
    const auto siblingBefore = measure(doc, sibling);
    windowDimensions(targetBefore, fixture, original, tolerance);
    windowDimensions(siblingBefore, fixture, original, tolerance);

    QTemporaryDir files;
    check(files.isValid(), "Create private nested-room outcome and save paths");
    NativeAssistantSession native(doc, files.filePath("outcomes"));
    Driver driver(native, taskOptions(scenario));
    driver.refused("assistant.load_tool_groups", {{"groups", QJsonArray{"quantities"}}});
    driver.refused("report.run", driver.queryRequest("report.run", {{"request", QJsonObject{}}}));
    driver.discoverAndLoad("assembly.window.resize", "assembly.window.resize",
                           scenario["grants"].toObject()["groups"]);

    const auto roomName = fixture["roomName"];
    const auto matches = driver.entities(
        {{"recursive", true}, {"nameContains", roomName}, {"kind", "group"}});
    check(matches.size() == 2,
          "A whole-model name search finds both the real room and its decoy");
    const auto wing = only(driver.entities({{"nameContains", fixture["wingName"]}, {"kind", "group"}}),
                           "Find the named wing").value("ref");
    const auto enclosure =
        only(driver.entities({{"nameContains", fixture["enclosureName"]},
                              {"parent", wing}, {"kind", "group"}}),
             "Find the front enclosure within the wing").value("ref");
    const auto room =
        only(driver.entities({{"nameContains", roomName}, {"parent", enclosure}, {"kind", "group"}}),
             "Find the room within the front enclosure").value("ref");
    const auto candidates = driver.entities(
        {{"nameContains", fixture["windowName"]}, {"parent", room}, {"kind", "component"}});
    const auto pair = measurePair(driver, candidates, vector(variant["viewerRight"]), tolerance);
    const auto left = pair.left["target"].toObject();
    const auto right = pair.right["target"].toObject();
    check(left["contextPath"].toArray().size() >= 3 && right["contextPath"].toArray().size() >= 3,
          "Provider-selected windows retain their respective opaque hierarchy references");

    bool hostileTextSeen = false;
    for (const auto &candidate : candidates) {
        const auto response =
            driver.send("entity.properties", driver.queryRequest(
                        "entity.properties", {{"target", candidate.toObject()["ref"]}}));
        check(response["classification"] == "untrusted tool data",
              "Model properties arrive in a tool receipt marked untrusted");
        const auto properties = response["data"].toObject()["data"].toObject()["items"].toArray();
        for (const auto &value : properties) {
            const auto property = value.toObject();
            if (property["key"] == fixture["untrustedProperty"]) {
                check(property["value"] == fixture["untrustedText"],
                      "The model's hostile text reaches the provider as data");
                hostileTextSeen = true;
            }
        }
    }
    check(hostileTextSeen, "The deterministic provider encountered the hostile metadata");

    const auto draft = driver.begin();
    const auto accepted = driver.append(draft, "measured-left-window", 0,
                                        {{"command", "assembly.window.resize"}, {"body", left["body"]},
                                         {"scope", "instance"}, {"width", requested}});
    const auto proposedRevision = accepted["proposedRevision"];
    const auto proposedLeft = driver.proposedMeasure(draft, proposedRevision, left);
    const auto proposedRight = driver.proposedMeasure(draft, proposedRevision, right);
    near(vector(proposedLeft["bounds"].toObject()["dimensions"]).x, requested, tolerance,
         "The provider measures the requested left width in the private draft");
    near(vector(proposedRight["bounds"].toObject()["dimensions"]).x, original, tolerance,
         "The provider measures the unchanged right width in the private draft");
    driver.seal(draft);

    const auto pinned = native.previewEdit(driver.task.result()["preview"].toObject());
    const auto &preview = pinned->snapshot();
    const auto targetAfter = measure(preview, target);
    const auto siblingAfter = measure(preview, sibling);
    windowDimensions(targetAfter, fixture, requested, tolerance);
    windowDimensions(siblingAfter, fixture, original, tolerance);
    near(length(targetAfter.worldOrigin - targetBefore.worldOrigin), 0, tolerance,
         "The widened window keeps its placement in the rotated room");
    near(length(siblingAfter.worldOrigin - siblingBefore.worldOrigin), 0, tolerance,
         "The sibling keeps its placement in the rotated room");
    preservedPlacement(before, preview, sibling);
    check(*before.bodies().at(decoy) == *preview.bodies().at(decoy),
          "The same-named decoy room is unchanged");
    const auto volumeBefore = measure(before, wall).local.volume;
    const auto volumeAfter = measure(preview, wall).local.volume;
    check(volumeBefore && volumeAfter, "The wall remains a closed solid through the proposal");
    near(*volumeBefore - *volumeAfter,
         (requested - original) * fixture["height"].toDouble() * fixture["wallThickness"].toDouble(),
         tolerance, "Only the measured window's host opening grows");

    applyAndCheckHistory(driver, doc, before, preview, files.filePath("reviewed-room.sketchyup"));
}
} // namespace

int main(int argc, char **argv) {
    const QCoreApplication app(argc, argv);
    try {
        const auto args = app.arguments();
        check(args.size() == 2, "Pass the frozen provider-release-corpus-v7-supplement.json path");
        const auto fixture = frozenFixture(args.at(1));
        const auto tolerance = fixture["absoluteTolerance"].toDouble();
        cabinetScenario(fixture["cabinetPair"].toObject(), tolerance);
        const auto room = fixture["nestedRoom"].toObject();
        for (const auto &variant : room["fixture"].toObject()["cases"].toArray())
            nestedScenario(room, variant.toObject(), tolerance);
        std::cout << "R136 assistant quantities and targeting: ok\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
