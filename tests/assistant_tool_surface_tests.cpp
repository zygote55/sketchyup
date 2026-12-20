// Guards the in-app assistant's provider-facing tool list (ADR 0030, ADR 0164).
//
// The tool list is re-sent on every provider turn, so its size is a per-turn input cost.
// Each surface below is compared byte-for-byte with a committed baseline
// (tests/assistant-tool-surface-baseline.json). It was dumped from the v1.0.1 build and
// re-pinned once, by R095.g, to add site.describe, terrain.describe and terrain.elevation_at
// (ADR 0168 decision 10). Any change to what the assistant sees therefore has to update that
// baseline deliberately.
//
//   assistant_tool_surface_tests            check against the baseline
//   assistant_tool_surface_tests --dump     print the current surfaces as a new baseline
//   assistant_tool_surface_tests --dump-v7  print the candidate grouped surfaces separately
//
// Before R095.g the source compiled unchanged against v1.0.1, which is how the first
// baseline was produced.
#include "automation/assistant.hpp"
#include "automation/commands.hpp"
#include "automation/inspection.hpp"
#include "automation/mcp.hpp"
#include "integrations/openai_provider.hpp"
#include "terrain_import_fixtures.hpp"
#include "core/wall_commands.hpp"
#include "wall_opening_fixture.hpp"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <cmath>
#include <iostream>
#include <optional>
using namespace sketchy;
namespace {
void check(bool ok, const std::string &message) {
    if (!ok)
        throw std::runtime_error(message);
}
QByteArray compact(const QJsonArray &value) {
    return QJsonDocument(value).toJson(QJsonDocument::Compact);
}
struct ToolSurface {
    QString name;
    QStringList commands;
    bool clarification{};
};
// The corpus v2 task authorizations (tests/local_provider_trial.cpp) and a superset of the
// desktop assistant: every assistant-authorizable command plus assistant.ask_user.
std::vector<ToolSurface> surfaces() {
    QStringList every;
    for (const auto &entry : commandCatalog()) {
        const auto name = entry.toObject()["name"].toString();
        // Drawing-sheet, component parameter, site, terrain, camera path, render preset, style,
        // catalog, placement layout and clearance assertion commands are outside this surface.
        if (!name.startsWith("drawing_") && !name.startsWith("component_parameter") &&
            !name.startsWith("site.") && !name.startsWith("terrain.") &&
            !name.startsWith("camera_path.") && !name.startsWith("render_preset.") &&
            !name.startsWith("wall.") && !name.startsWith("style.") && !name.startsWith("catalog.") &&
            !name.startsWith("layout.") && name != "assert.clearance")
            every.append(name);
    }
    return {{"inspection-only", {}, false},
            {"room", {"assembly.room"}, false},
            {"resize", {"assembly.window.resize"}, false},
            {"advanced",
             {"assembly.roof", "assembly.stairs", "assembly.table", "assembly.cabinet",
              "assert.measurement"},
             false},
            {"site", {"assembly.site_place", "assert.measurement"}, false},
            {"every-command-with-clarification", every, true}};
}
QJsonObject firstRequest(const ToolSurface &surface) {
    AssistantTask::Options options;
    options.prompt = "Tool surface fixture.";
    options.provider = "OpenAI";
    options.model = "tool-surface-fixture";
    options.allowedCommands = surface.commands;
    options.clarificationAvailable = surface.clarification;
    AssistantTask task(
        AssistantBackend{[](const QJsonObject &) { return QJsonObject{}; },
                         [] {
                             return QJsonObject{{"documentId", "tool-surface-document"},
                                                {"revision", "1"}};
                         }},
        options);
    const auto request = task.nextRequest();
    check(bool(request), "First provider request");
    return *request;
}
QJsonObject describe(const QJsonObject &request) {
    const auto tools = request["tools"].toArray();
    const auto bytes = compact(tools);
    // The ChatGPT-plan wire form the release corpus uses (R086.ca/R086.cb "serialized tools").
    // Only serialize the schema projection. A fresh adapter has no transcript
    // of the group-loading calls that led to this turn.
    auto catalogRequest = request;
    catalogRequest.remove("messages");
    const auto wire = compact(OpenAiConversation(true).request(catalogRequest)["tools"].toArray());
    QJsonArray names;
    for (const auto &tool : tools)
        names.append(tool.toObject()["name"]);
    return {{"toolCount", tools.size()},
            {"toolsBytes", bytes.size()},
            {"toolsSha256",
             QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())},
            {"chatGptPlanToolsBytes", wire.size()},
            {"names", names}};
}
// Every operation/query/command discriminator reachable anywhere in a schema.
void discriminators(const QJsonValue &value, QStringList &out) {
    if (value.isArray())
        for (const auto &item : value.toArray())
            discriminators(item, out);
    if (!value.isObject())
        return;
    const auto object = value.toObject();
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (it.key() == "name" && it.value().isString())
            out.append(it.value().toString());
        if ((it.key() == "operation" || it.key() == "query" || it.key() == "command") &&
            it.value().toObject().contains("const"))
            out.append(it.value().toObject()["const"].toString());
        discriminators(it.value(), out);
    }
}
// Capture the tools actually serialized on each turn, including replacement of
// previously loaded groups. Keep the six legacy surfaces independently pinned.
QJsonObject groupedSurfaces() {
    AssistantTask::Options options;
    options.prompt = "Grouped tool surface fixture.";
    options.provider = "OpenAI";
    options.model = "tool-surface-fixture";
    options.toolMode = AssistantTask::ToolMode::CompactV1;
    options.clarificationAvailable = true;
    options.allowedCommands = surfaces().back().commands;
    options.allowedCommands.append("component_parameter.override");
    options.allowReportRead = options.allowPlacementParameterOverrides = true;
    AssistantTask task(
        AssistantBackend{[](const QJsonObject &) -> QJsonObject {
                             throw std::runtime_error("Group loading reached the document");
                         },
                         [] {
                             return QJsonObject{{"documentId", "tool-surface-document"},
                                                {"revision", "1"}};
                         }},
        options);
    QJsonObject pins;
    auto request = task.nextRequest();
    check(bool(request), "Grouped first request");
    const auto core = describe(*request);
    pins["core"] = core;
    const QStringList groups{"appearance", "assembly", "components", "geometry", "measurements",
                             "model", "parameters", "presentation", "quantities", "site"};
    for (const auto &group : groups) {
        AssistantReply reply;
        reply.calls.push_back({"load-" + group, "assistant.load_tool_groups",
                               QJsonObject{{"groups", QJsonArray{group}}}});
        reply.inputTokens = reply.outputTokens = 1;
        check(task.accept(request->value("attemptId").toString(), reply), "Load grouped tools");
        request = task.nextRequest();
        check(bool(request), "Next grouped request for " + group.toStdString());
        const auto message = request->value("messages").toArray().last().toObject();
        check(!message["isError"].toBool(), "Unavailable tool group " + group.toStdString());
        const auto current = describe(*request);
        check(current != core, "Group adds tools or command schemas");
        QStringList names;
        discriminators(request->value("tools"), names);
        for (const auto &name : names)
            check(name != "transaction.commit" && name != "document.save" &&
                      !name.startsWith("catalog.") && !name.startsWith("report.schedule") &&
                      !name.startsWith("wall.") && !name.startsWith("layout.") &&
                      !name.startsWith("drawing_") && name != "assert.clearance" &&
                      (!name.startsWith("component_parameter.") ||
                       (name == "component_parameter.override" && group == "parameters")) &&
                      (name != "report.run" || group == "quantities"),
                  "Unexpected grant in group " + group.toStdString() + " for " + name.toStdString());
        pins[group] = current;
    }
    return pins;
}
bool isDrawing(const QString &name) { return name.startsWith("drawing_"); }
// ADR 0168 decision 10: the only site and terrain names the assistant sees.
const QStringList terrainVisible{"site.describe", "terrain.describe", "terrain.elevation_at"};
bool isSiteOrTerrain(const QString &name) {
    return name.startsWith("site.") || name.startsWith("terrain.");
}
// ADR 0173 decision 13: the three presentation queries are the only camera path, render preset
// and presentation names the assistant sees; their commands stay hidden.
const QStringList presentationVisible{"camera_path.describe", "render_preset.describe",
                                      "presentation.describe"};
bool isPresentation(const QString &name) {
    return name.startsWith("camera_path.") || name.startsWith("render_preset.") ||
           name.startsWith("presentation.");
}
void testSharedDispatch() {
    QTemporaryDir files;
    check(files.isValid(), "Create the assistant session fixture directory");
    AutomationSession session({{}, files.path() + "/model.sketchyup", files.path() + "/outcomes",
                               true});
    const auto state = session.execute({{"apiVersion", 1}, {"operation", "session.describe"}});
    const QJsonObject scope{{"apiVersion", 1}, {"documentId", state["documentId"]}};
    auto query = [&](const QString &name, QJsonObject request = {}) {
        request["apiVersion"] = 1;
        request["documentId"] = state["documentId"];
        request["expectedRevision"] = state["revision"];
        request["query"] = name;
        return request;
    };
    AssistantTask::Options options;
    options.prompt = "Inspect the model and check for unused records.";
    options.provider = "fixture";
    options.model = "fixture";
    options.allowedCommands = {"document.purge_unused"};

    const auto describe = query("document.describe");
    const auto inventory = query("document.inventory", {{"kind", "tag"}});
    const auto terrain = query("entities.query", {{"kind", "terrain"}});
    for (const auto &request : {inventory, terrain})
        check(session.execute(request)["data"].isObject(), "Headless accepts external inspection");

    int backendCalls{};
    const AssistantBackend backend{[&](const QJsonObject &request) {
                                       ++backendCalls;
                                       return session.execute(request);
                                   },
                                   [&] { return state; }};
    auto rejectContext = [](auto &backend, const AssistantTask::Options &options) {
        try {
            AssistantTask task(backend, options);
            check(false, "External context must be rejected");
        } catch (const InspectionError &error) {
            check(error.code() == "INVALID_REQUEST", error.what());
        }
    };
    for (const auto &request : {inventory, terrain}) {
        options.context = {describe, request};
        rejectContext(backend, options);
        check(backendCalls == 0, "Validate all context before dispatching any query");
        rejectContext(session, options);
    }
    options.context = {describe};

    auto tool = [](AssistantTask &task, const QString &name, const QJsonObject &arguments,
                   const QString &errorCode = {}) {
        const auto request = task.nextRequest();
        check(bool(request), "Assistant provider request");
        AssistantReply reply;
        reply.calls.push_back({request->value("attemptId").toString(), name, arguments});
        reply.inputTokens = 10;
        reply.outputTokens = 5;
        check(task.accept(request->value("attemptId").toString(), reply), "Provider reply accepted");
        const auto message = task.transcript().last().toObject();
        const auto data = message["data"].toObject();
        check(message["isError"].toBool() == !errorCode.isEmpty() &&
                  (errorCode.isEmpty() || data["code"] == errorCode),
              QJsonDocument(message).toJson(QJsonDocument::Compact).toStdString());
        return data;
    };
    {
        AssistantTask task(backend, options);
        check(backendCalls == 1, "Dispatch valid Shared context");
        tool(task, "document.inventory", inventory, "UNSUPPORTED_CAPABILITY");
        tool(task, "entities.query", terrain, "INVALID_REQUEST");
        auto inspect = scope;
        inspect["operation"] = "transaction.inspect";
        inspect["transactionId"] = "00000000-0000-0000-0000-000000000001";
        for (const auto &nested : {inventory, terrain}) {
            inspect["request"] = nested;
            tool(task, "transaction.inspect", inspect, "INVALID_REQUEST");
        }
        check(backendCalls == 1, "Reject external provider requests before backend dispatch");
    }
    {
        AssistantTask task(session, options);
        const auto entities = tool(task, "entities.query", query("entities.query"));
        check(entities["data"].isObject(), "Session-backed assistant accepts Shared queries");
        auto begin = scope;
        begin["operation"] = "transaction.begin";
        begin["expectedRevision"] = state["revision"];
        const auto draft = tool(task, "transaction.begin", begin)["transactionId"].toString();
        check(!draft.isEmpty(), "Assistant creates a private session draft");
        auto apply = scope;
        apply["operation"] = "transaction.apply";
        apply["transactionId"] = draft;
        apply["expectedVersion"] = 0;
        apply["operationId"] = "purge-check";
        apply["commands"] =
            QJsonArray{QJsonObject{{"command", "document.purge_unused"}, {"dryRun", true}}};
        try {
            session.execute(apply);
            check(false, "Headless dispatch must direct dry-run purge to the read-only query");
        } catch (const InspectionError &error) {
            check(error.code() == "INVALID_OPERATION" &&
                      QString::fromUtf8(error.what()).contains("document.unused_records"),
                  error.what());
        }
        const auto result = tool(task, "transaction.apply", apply, "INVALID_OPERATION");
        check(!result["message"].toString().contains("document.unused_records"),
              "Shared no-edit refusal must not recommend an unavailable external query");
        check(session.execute({{"apiVersion", 1}, {"operation", "transaction.describe"},
                               {"documentId", state["documentId"]}, {"transactionId", draft}})
                      ["stageVersion"] == 0,
              "A dry run never advances the assistant draft");
    }
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        if (argc == 2 && QByteArray(argv[1]) == "--dump-v7") {
            std::cout << QJsonDocument(groupedSurfaces()).toJson().constData();
            return 0;
        }
        if (argc == 2 && QByteArray(argv[1]) == "--dump") {
            QJsonObject result;
            for (const auto &surface : surfaces())
                result[surface.name] = describe(firstRequest(surface));
            std::cout << QJsonDocument(result).toJson().constData();
            return 0;
        }
        // R099.c: write each surface's first provider request (the ChatGPT-plan wire form the
        // corpus uses) to <dir>/<surface>.json, for the offline token measurement in the ADR notes.
        if (argc == 3 && QByteArray(argv[1]) == "--requests") {
            for (const auto &surface : surfaces()) {
                QFile file(QString(argv[2]) + "/" + surface.name + ".json");
                check(file.open(QIODevice::WriteOnly), "Open request dump");
                file.write(QJsonDocument(OpenAiConversation(true).request(firstRequest(surface)))
                               .toJson(QJsonDocument::Compact));
            }
            return 0;
        }
        QFile grouped(SOURCE_DIR "/tests/assistant-tool-surface-v7.json");
        check(grouped.open(QIODevice::ReadOnly), "Read grouped assistant pins");
        check(groupedSurfaces() == QJsonDocument::fromJson(grouped.readAll()).object(),
              "Grouped provider tools changed. Review --dump-v7 and the candidate corpus.");
        QFile file(SOURCE_DIR "/tests/assistant-tool-surface-baseline.json");
        check(file.open(QIODevice::ReadOnly), "Read the assistant tool-surface baseline");
        const auto baseline = QJsonDocument::fromJson(file.readAll()).object();
        const auto expected = baseline["surfaces"].toObject();
        check(expected.size() == int(surfaces().size()), "Baseline covers every surface");
        for (const auto &surface : surfaces()) {
            const auto name = surface.name.toStdString();
            const auto request = firstRequest(surface);
            // 1. No drawing-sheet operation, query or command anywhere in the provider schemas,
            // including transaction.inspect requests and transaction.apply command lists.
            QStringList found;
            discriminators(request["tools"], found);
            check(!found.isEmpty(), name + ": discriminators found");
            // R100.f1 (ADR 0174 decision 9): the edge stroke stays off every assistant schema, so
            // the pinned bytes below do not move when the shared style schema gains it.
            check(!QJsonDocument(request["tools"].toArray())
                       .toJson(QJsonDocument::Compact)
                       .contains("edgeStroke"),
                  name + ": assistant sees the edge stroke");
            for (const auto &entry : found)
                check(!isDrawing(entry) && !entry.startsWith("wall.") && !entry.startsWith("layout.") &&
                          entry != "assert.clearance" &&
                          (!isSiteOrTerrain(entry) || terrainVisible.contains(entry)) &&
                          (!isPresentation(entry) || presentationVisible.contains(entry)),
                      name + ": assistant sees " + entry.toStdString());
            // The three decision-10 queries are top-level tools on every surface.
            QStringList top;
            for (const auto &tool : request["tools"].toArray())
                top.append(tool.toObject()["name"].toString());
            for (const auto &query : terrainVisible)
                check(top.contains(query), name + ": assistant lacks " + query.toStdString());
            for (const auto &query : presentationVisible)
                check(top.contains(query), name + ": assistant lacks " + query.toStdString());
            // ADR 0175 decision 12 (R101.d): the report query and the report schedule operation
            // stay off the provider surface on every surface, so the baseline is unchanged.
            for (const auto *report : {"report.run", "report.schedule"})
                check(!top.contains(report), name + ": assistant sees " + report);
            // R100.b2 (ADR 0174 decision 9): the material texture size stays off every assistant
            // schema, so the pinned bytes below do not move when the material commands gain it.
            check(!QJsonDocument(request["tools"].toArray())
                       .toJson(QJsonDocument::Compact)
                       .contains("textureSize"),
                  name + ": assistant sees the material texture size");
            // 2. The surface equals the baseline byte for byte.
            const auto actual = describe(request);
            const auto want = expected[surface.name].toObject();
            for (const auto *key : {"toolCount", "toolsBytes", "toolsSha256",
                                    "chatGptPlanToolsBytes", "names"})
                check(actual[key] == want[key],
                      name + ": " + key + " differs from the baseline: " +
                          QJsonDocument(QJsonObject{{"actual", actual[key]}})
                              .toJson(QJsonDocument::Compact)
                              .toStdString());
        }
        testSharedDispatch();
        for (const auto *command : {"layout.align", "layout.distribute", "assert.clearance"}) {
            try {
                firstRequest({"placement", {command}, false});
                check(false, std::string("Authorization must be rejected: ") + command);
            } catch (const InspectionError &error) {
                check(error.code() == "UNSUPPORTED_CAPABILITY", error.what());
            }
        }
        {
            AssistantTask::Options options;
            options.prompt = "Check the gap.";
            options.provider = options.model = "fixture";
            options.allowedCommands = {"geometry.face"};
            int calls{};
            AssistantBackend backend{[&](const QJsonObject &) {
                                         ++calls;
                                         return QJsonObject{};
                                     },
                                     [] { return QJsonObject{{"documentId", "doc"}, {"revision", "1"}}; }};
            const QJsonObject query{{"apiVersion", 1}, {"documentId", "doc"},
                                    {"expectedRevision", "1"}, {"query", clearanceInspectionQuery},
                                    {"bodies", QJsonArray{"1", "2"}}};
            options.context = {query};
            try {
                AssistantTask task(backend, options);
                check(false, "Clearance context must be denied");
            } catch (const InspectionError &error) {
                check(error.code() == "INVALID_REQUEST", error.what());
            }
            options.context = {};
            AssistantTask task(backend, options);
            const QJsonObject nested{{"apiVersion", 1}, {"documentId", "doc"},
                                     {"operation", "transaction.inspect"},
                                     {"transactionId", "00000000-0000-0000-0000-000000000001"},
                                     {"request", query}};
            for (bool direct : {true, false}) {
                const auto request = task.nextRequest();
                check(bool(request), "Assistant request available");
                AssistantReply reply;
                reply.calls.push_back({direct ? "1" : "2",
                                       direct ? clearanceInspectionQuery : "transaction.inspect",
                                       direct ? query : nested});
                reply.inputTokens = 10;
                reply.outputTokens = 5;
                check(task.accept(request->value("attemptId").toString(), reply), "Reply accepted");
                const auto message = task.transcript().last().toObject();
                check(calls == 0 && message["isError"] == true &&
                          message["data"].toObject()["code"] ==
                              (direct ? "UNSUPPORTED_CAPABILITY" : "INVALID_REQUEST"),
                      "Clearance must be rejected before assistant dispatch");
            }
        }
        // 3. Drawing commands cannot be authorized for, or called by, an assistant task.
        {
            ToolSurface sheet{"sheet", {"drawing_sheet.create"}, false};
            try {
                firstRequest(sheet);
                check(false, "Drawing command authorization must be rejected");
            } catch (const InspectionError &error) {
                check(error.code() == "UNSUPPORTED_CAPABILITY", error.what());
            }
            AssistantTask::Options options;
            options.prompt = "List the drawing sheets.";
            options.provider = "fixture";
            options.model = "fixture";
            int backendCalls{};
            AssistantTask task(AssistantBackend{[&](const QJsonObject &) {
                                                    ++backendCalls;
                                                    return QJsonObject{};
                                                },
                                                [] {
                                                    return QJsonObject{{"documentId", "doc"},
                                                                       {"revision", "1"}};
                                                }},
                               options);
            const auto request = task.nextRequest();
            check(bool(request), "Inspection-only request");
            AssistantReply reply;
            reply.calls.push_back({"1", "drawing_sheets.query",
                                   QJsonObject{{"apiVersion", 1},
                                               {"documentId", "doc"},
                                               {"expectedRevision", "1"},
                                               {"query", "drawing_sheets.query"}}});
            reply.inputTokens = 10;
            reply.outputTokens = 5;
            check(task.accept(request->value("attemptId").toString(), reply), "Reply accepted");
            const auto next = task.nextRequest();
            check(bool(next), "Tool error is returned to the provider");
            const auto message = next->value("messages").toArray().last().toObject();
            check(message["isError"].toBool() &&
                      QJsonDocument(message).toJson().contains("UNSUPPORTED_CAPABILITY") &&
                      backendCalls == 0,
                  "A drawing query call is outside the assistant's authorization");
        }
        // 4. MCP keeps every drawing-sheet tool, so external agents still drive sheets.
        {
            QStringList names;
            QStringList nested;
            for (const auto &tool : mcpToolCatalog()) {
                names.append(tool.toObject()["name"].toString());
                discriminators(tool.toObject()["inputSchema"], nested);
            }
            for (const auto *query :
                 {"drawing_sheets.query", "drawing_sheet.describe", "drawing_views.status",
                  "drawing_view.describe", "drawing_items.query", "drawing_item.describe",
                  "drawing_item.reattach_candidates", "drawing_sheets.export_preflight"})
                check(names.contains(query), std::string("MCP lists ") + query);
            for (const auto *command : {"drawing_sheet.create", "drawing_view.create",
                                        "drawing_item.create", "drawing_view.accept"})
                check(nested.contains(command),
                      std::string("MCP transaction.apply accepts ") + command);
            check(nested.contains("assert.clearance"),
                  "MCP transaction.apply accepts assert.clearance");
            // MCP exposes every site and terrain query and command (ADR 0168 decision 10).
            for (const auto *query : {"site.describe", "site.convert", "terrain.describe",
                                      "terrain.elevation_at"})
                check(names.contains(query), std::string("MCP lists ") + query);
            for (const auto *command :
                 {"site.set", "site.reanchor", "terrain.import", "terrain.inspect_source",
                  "terrain.create_from_edges", "terrain.set_parameters", "terrain.regenerate",
                  "terrain.set_display", "terrain.explode"})
                check(nested.contains(command),
                      std::string("MCP transaction.apply accepts ") + command);
            // R100.f1: MCP's document.style takes the optional edge stroke.
            check(QJsonDocument(commandDescription("document.style"))
                      .toJson(QJsonDocument::Compact)
                      .contains("edgeStroke"),
                  "MCP document.style accepts the edge stroke");
        }
        // R100.b2: MCP's material commands take the texture size. They are nested in the
        // transaction tools' schemas, so count the field across every MCP tool.
        {
            int sized = 0;
            for (const auto &tool : mcpToolCatalog())
                sized += QJsonDocument(tool.toObject()["inputSchema"].toObject())
                             .toJson(QJsonDocument::Compact)
                             .count("textureSize");
            check(sized >= 2, "MCP material.create and material.edit accept the texture size");
        }
        {
            QStringList exposed;
            for (const auto &tool : mcpToolCatalog())
                discriminators(tool.toObject()["inputSchema"], exposed);
            for (const auto *command : {"wall.create", "wall.move_node", "wall.detach_end", "wall.slide",
                                        "wall.opening.set", "wall.opening.detach", "wall.opening.delete",
                                        "wall.rule.fixed", "wall.rule.spacing", "wall.rule.release"}) {
                check(exposed.contains(command), std::string("MCP command missing: ") + command);
                try {
                    firstRequest({"walls", {command}, false});
                    check(false, std::string("Unexpected assistant authorization: ") + command);
                } catch (const InspectionError &error) {
                    check(error.code() == "UNSUPPORTED_CAPABILITY", error.what());
                }
            }
            Document doc;
            const auto wall = createWall(doc, WallPointNode{0, 0}, WallPointNode{6, 0}, .2);
            const auto fixture = test::createWallOpeningFixture(doc);
            setWallOpening(doc, fixture.window,
                           {wall, WallSide::Left, WallOpeningKind::Window, 3, 1, 1, 1.2});
            const auto document = QString::fromStdString(doc.identity());
            const auto revision = QString::number(doc.revision());
            AssistantTask::Options options;
            options.provider = options.model = "fixture";
            options.prompt = "Inspect the model";
            for (const auto *query : {"document.describe", "entities.query"})
                options.context.append(QJsonObject{{"apiVersion", 1}, {"documentId", document},
                                                    {"expectedRevision", revision}, {"query", query}});
            int calls = 0;
            AssistantTask task(AssistantBackend{
                [&](const QJsonObject &request) {
                    ++calls;
                    return inspectDocument(doc, request);
                },
                [&] { return QJsonObject{{"documentId", document}, {"revision", revision}}; }}, options);
            const auto first = task.nextRequest();
            check(first && calls == 2, "Read wall document and entities for context");
            const auto context = QJsonDocument(first->value("messages").toArray()).toJson();
            check(context.contains("Wall 1") && !context.contains("wallGraph") &&
                      !context.contains("wallOpening") && !context.contains("\"wall\""),
                  "Assistant receives ordinary summaries without authored wall bindings");
            AssistantReply reply;
            reply.calls.push_back({"1", "wall.slide", {{"wall", "1"}, {"distance", 1}}});
            reply.inputTokens = reply.outputTokens = 5;
            check(task.accept(first->value("attemptId").toString(), reply), "Wall call received");
            const auto next = task.nextRequest();
            check(next && calls == 2 && QJsonDocument(next->value("messages").toArray())
                                          .toJson().contains("UNSUPPORTED_CAPABILITY"),
                  "Refuse an unadvertised wall command before backend dispatch");
        }
        // 5. Site and terrain commands cannot be authorized for an assistant task, and the
        // hidden query site.convert is rejected without reaching the document.
        {
            for (const auto *command :
                 {"site.set", "site.reanchor", "terrain.import", "terrain.inspect_source",
                  "terrain.create_from_edges", "terrain.set_parameters", "terrain.regenerate",
                  "terrain.set_display", "terrain.explode"}) {
                try {
                    firstRequest({"terrain", {command}, false});
                    check(false, std::string("Authorization must be rejected: ") + command);
                } catch (const InspectionError &error) {
                    check(error.code() == "UNSUPPORTED_CAPABILITY", error.what());
                }
            }
            AssistantTask::Options options;
            options.prompt = "Convert a point to site coordinates.";
            options.provider = "fixture";
            options.model = "fixture";
            int backendCalls{};
            AssistantTask task(AssistantBackend{[&](const QJsonObject &) {
                                                    ++backendCalls;
                                                    return QJsonObject{};
                                                },
                                                [] {
                                                    return QJsonObject{{"documentId", "doc"},
                                                                       {"revision", "1"}};
                                                }},
                               options);
            const auto request = task.nextRequest();
            check(bool(request), "Inspection-only request");
            AssistantReply reply;
            reply.calls.push_back({"1", "site.convert",
                                   QJsonObject{{"apiVersion", 1},
                                               {"documentId", "doc"},
                                               {"expectedRevision", "1"},
                                               {"query", "site.convert"},
                                               {"to", "site"},
                                               {"points", QJsonArray{QJsonArray{0, 0, 0}}}}});
            reply.inputTokens = 10;
            reply.outputTokens = 5;
            check(task.accept(request->value("attemptId").toString(), reply), "Reply accepted");
            const auto next = task.nextRequest();
            check(bool(next), "Tool error is returned to the provider");
            const auto message = next->value("messages").toArray().last().toObject();
            check(message["isError"].toBool() &&
                      QJsonDocument(message).toJson().contains("UNSUPPORTED_CAPABILITY") &&
                      backendCalls == 0,
                  "site.convert is outside the assistant's authorization");
        }
        // 6. The assistant calls the three queries on a document with an imported terrain
        // (the R095.c UTM fixture, which also establishes the site origin).
        {
            Document doc;
            executeBatch(
                doc, QJsonObject{
                         {"apiVersion", 1},
                         {"documentId", QString::fromStdString(doc.identity())},
                         {"expectedRevision", QString::number(doc.revision())},
                         {"commands",
                          QJsonArray{QJsonObject{
                              {"command", "terrain.import"},
                              {"data", QString::fromLatin1(terrain_fixture::terrainUtm().toBase64())},
                              {"format", "dxf"},
                              {"crs", "EPSG:32633"},
                              {"roles", QJsonObject{{"BOUNDARY", "boundary"}, {"POND", "hole"}}}}}}});
            check(doc.site().has_value(), "The fixture establishes a site origin");
            Id terrain{};
            for (const auto &[id, body] : doc.bodies())
                if (body->kind == BodyKind::Terrain)
                    terrain = id;
            check(terrain != 0, "The fixture imports one terrain");
            // A tile vertex in world (model) coordinates: elevation_at returns its Z exactly.
            std::optional<Vec3> vertex;
            for (const auto &[id, body] : doc.bodies())
                if (!vertex && body->parent == terrain && !body->surface.vertices.empty())
                    vertex = doc.worldTransform(id).point(body->surface.vertices.begin()->second);
            check(bool(vertex), "The terrain has tiles");
            const auto documentId = QString::fromStdString(doc.identity());
            const auto revision = QString::number(doc.revision());
            AssistantTask::Options options;
            options.prompt = "How high is the ground at this point?";
            options.provider = "fixture";
            options.model = "fixture";
            AssistantTask task(
                AssistantBackend{[&](const QJsonObject &request) {
                                     return inspectDocument(doc, request);
                                 },
                                 [&] {
                                     return QJsonObject{{"documentId", documentId},
                                                        {"revision", revision}};
                                 }},
                options);
            auto pending = task.nextRequest();
            check(bool(pending), "Terrain inspection request");
            int count{};
            auto call = [&](const QString &name, QJsonObject args) {
                args["apiVersion"] = 1;
                args["documentId"] = documentId;
                args["expectedRevision"] = revision;
                args["query"] = name;
                AssistantReply reply;
                reply.calls.push_back({QString::number(++count), name, args});
                reply.inputTokens = 10;
                reply.outputTokens = 5;
                check(task.accept(pending->value("attemptId").toString(), reply),
                      "Terrain query reply accepted");
                pending = task.nextRequest();
                check(bool(pending), "Next provider turn");
                const auto message = pending->value("messages").toArray().last().toObject();
                check(!message["isError"].toBool(), QJsonDocument(message).toJson().constData());
                // The inspection envelope carries the query's own result in "data".
                return message["data"].toObject()["data"].toObject();
            };
            const auto site = call("site.describe", {});
            check(site["established"] == true && site["units"] == "m" &&
                      site["origin"].toObject()["easting"].toDouble() == doc.site()->easting &&
                      site["crs"] == "EPSG:32633",
                  "site.describe returns the origin in metres");
            const auto described = call("terrain.describe", {{"body", QString::number(terrain)}});
            check(described["body"] == QString::number(terrain) &&
                      described["triangles"].toDouble() > 0 && described["units"] == "m" &&
                      described["elevationRange"].toArray().size() == 2,
                  "terrain.describe returns the terrain");
            const auto heights = call(
                "terrain.elevation_at",
                {{"body", QString::number(terrain)},
                 {"points", QJsonArray{QJsonArray{vertex->x, vertex->y}, QJsonArray{9e5, 9e5}}}});
            const auto points = heights["points"].toArray();
            check(heights["space"] == "model" && heights["units"] == "m" && points.size() == 2,
                  "terrain.elevation_at answers in model metres");
            check(points[0].toObject()["found"] == true &&
                      std::abs(points[0].toObject()["elevation"].toDouble() - vertex->z) <= 1e-9,
                  "elevation_at returns a tile vertex's elevation");
            check(points[1].toObject()["found"] == false &&
                      points[1].toObject()["elevation"].isNull(),
                  "Off the terrain, found is false and elevation is null");
            check(doc.revision() == revision.toULongLong(), "The queries change nothing");
        }
        std::cout << "The assistant's provider tool list has no drawing-sheet tools, shows only "
                     "the decision-10 site and terrain queries and the ADR 0173 presentation queries, and equals the baseline; "
                     "MCP still exposes every tool\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
