#include "automation/compact_mcp.hpp"
#include "automation/compact_targets.hpp"
#include "automation/model_recipes.hpp"
#include "automation/session.hpp"
#include "core/entity_measure.hpp"
#include "core/groups.hpp"
#include "core/tags.hpp"
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <iostream>
#include <numbers>
#include <thread>

using namespace sketchy;

namespace {
void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <class F> QJsonObject rejects(const char *code, const char *path, F call) {
    try {
        call();
    } catch (const std::exception &e) {
        const auto error = compactMcpFailure(e);
        if (error["code"] == code && error["path"] == path)
            return error;
        throw std::runtime_error("Unexpected error: " +
                                 QJsonDocument(error).toJson(QJsonDocument::Compact).toStdString());
    }
    throw std::runtime_error(std::string("Expected error: ") + code);
}

QJsonObject item(const QJsonObject &page, int index = 0) {
    return page["items"].toArray().at(index).toObject();
}

QString handle(const QJsonObject &page, int index = 0) {
    return item(page, index)["targetHandle"].toString();
}

Id addMarker(Document &doc) {
    return doc.addFace({{{-1, -1, 0}, {0, -1, 0}, {-1, 0, 0}}}, "Marker");
}

void nestedRoom(int allocationOffset) {
    Document doc;
    for (int i = 0; i < allocationOffset; ++i)
        doc.erase(addMarker(doc));
    const auto roomRecipe = executeModelRecipe(doc, {{"command", "assembly.room"}}).report;
    const auto room = roomRecipe["room"].toString().toULongLong();
    const auto windows = roomRecipe["windows"].toArray();
    const auto left = windows[0].toObject()["body"].toString().toULongLong();
    const auto right = windows[1].toObject()["body"].toString().toULongLong();
    check(room && left && right, "The recipe provides a room and two component placements");

    const auto building = createGroup(doc, {room}, "Building");
    doc.transform(building, Transform::translation({20, 60, 0}) *
                                Transform::rotation({0, 0, 1}, std::numbers::pi / 2));
    const auto duplicate = createGroup(doc, {addMarker(doc)}, "Recipe room");
    setEntityProperties(doc, duplicate, {{"role", std::string("room")}});
    renameEntity(doc, right, "Window A");

    const auto folder = createTag(doc, "Interior", 0, true);
    const auto roomTag = createTag(doc, "Rooms", folder);
    assignTag(doc, room, roomTag);
    editTag(doc, folder, {}, {}, false);

    const auto revision = doc.revision();
    auto now = CompactTargets::Clock::time_point{};
    CompactTargets targets(doc, [&] { return now; });
    const auto rooms = targets.find({{"filters", QJsonObject{{"role", "ROOM"}}}});
    check(rooms["matchStatus"] == "multiple" && rooms["total"] == 2 && !rooms.contains("targetHandle"),
          "Duplicate rooms require caller selection");
    const auto roomHandle = handle(targets.find({{"filters", QJsonObject{{"tag", " Rooms "}}}}));
    check(targets.lookup(roomHandle, false)(doc) == room, "The tag selects the intended frame");
    rejects("CONTEXT_MISMATCH", "/targetHandle", [&] { targets.lookup(roomHandle, true); });

    QJsonObject request{
        {"subtreeHandle", roomHandle},
        {"filters", QJsonObject{{"kind", "component"}, {"role", "window"},
                                {"definition", "Recipe window"}, {"visibility", "hidden"}}},
        {"bounds", QJsonObject{{"minimum", QJsonArray{0, 0, .5}}, {"maximum", QJsonArray{2, .5, 3}},
                               {"relation", "center"}}}};
    rejects("INVALID_REQUEST", "/frame", [&] { targets.find(request); });
    request["frame"] = QJsonObject{{"space", "local"}};
    rejects("INVALID_REQUEST", "/frame/targetHandle", [&] { targets.find(request); });
    request["frame"] = QJsonObject{{"space", "local"}, {"targetHandle", roomHandle}};
    const auto result = targets.find(request);
    const auto leftHandle = handle(result);
    check(result["matchStatus"] == "unique" && targets.lookup(leftHandle, true)(doc) == left,
          "The left window is identified geometrically in the rotated room frame");
    const auto located = item(result);
    check(located["reasons"].toArray().contains("bounds") &&
              located["reasons"].toArray().contains("definition") &&
              located["reasons"].toArray().contains("visibility") &&
              located["worldOrigin"].toArray().at(0).toDouble() > 10,
          "The page explains hard filters and exposes a world-space origin");
    auto visible = request;
    auto filters = visible["filters"].toObject();
    filters["visibility"] = "visible";
    visible["filters"] = filters;
    check(targets.find(visible)["total"] == 0, "Tag folder visibility propagates through the hierarchy");
    const auto parts = targets.find({{"subtreeHandle", leftHandle},
                                     {"filters", QJsonObject{{"material", "Window frame"},
                                                             {"role", "frame"}}}});
    check(parts["matchStatus"] == "unique" && item(parts)["kind"] == "geometry",
          "Material and authored member role work inside a component placement");
    const auto member = targets.lookup(handle(parts), false);
    check(doc.bodies().at(member(doc))->parent == left, "A component member retains its placement path");

    check(doc.revision() == revision, "Target discovery is read-only");
    doc.markSaved();
    const auto retained = targets.lookup(leftHandle, true);
    auto candidate = doc.readSnapshot();
    check(retained(candidate) == left, "An unchanged save preserves admitted targets");
    reparentPreservingWorld(candidate, room, duplicate);
    rejects("INVALID_HANDLE", "/targetHandle", [&] { retained(candidate); });
    Document foreign;
    rejects("INVALID_HANDLE", "/targetHandle", [&] { retained(foreign); });
    CompactTargets foreignConnection(doc);
    rejects("INVALID_HANDLE", "/targetHandle", [&] { foreignConnection.lookup(leftHandle, true); });

    now += std::chrono::seconds(60);
    rejects("INVALID_HANDLE", "/targetHandle", [&] { targets.lookup(leftHandle, true); });
    check(retained(doc) == left, "Admitted provenance survives expiration of the original token");

    const auto freshRoom = handle(targets.find({{"filters", QJsonObject{{"tag", "Rooms"}}}}));
    reparentPreservingWorld(doc, room, duplicate);
    doc.undo();
    rejects("INVALID_HANDLE", "/targetHandle", [&] { targets.lookup(freshRoom, false); });
    targets.close();
    rejects("WRONG_DOCUMENT", "", [&] { targets.find({}); });
}

void paging() {
    Document doc;
    const Id broad = addMarker(doc), exact = addMarker(doc), prefix = addMarker(doc),
             duplicate = addMarker(doc);
    renameEntity(doc, broad, "Outer window member");
    renameEntity(doc, exact, "Window");
    renameEntity(doc, prefix, "Window member");
    renameEntity(doc, duplicate, "Window");
    auto now = CompactTargets::Clock::time_point{};
    CompactTargets targets(doc, [&] { return now; });
    QJsonObject request{{"text", "window"}, {"limit", 1}};
    const auto first = targets.find(request);
    check(first["total"] == 4 && first["matchStatus"] == "multiple" &&
              targets.lookup(handle(first), false)(doc) == exact &&
              item(first)["reasons"].toArray().contains("name_exact"),
          "Rank and ambiguity describe the entire result, even with a page size of one");
    request["cursor"] = first["nextCursor"];
    request["text"] = " WINDOW ";
    const auto second = targets.find(request);
    check(targets.lookup(handle(second), false)(doc) == duplicate,
          "The same rank uses a stable hierarchy tie breaker");
    now += std::chrono::seconds(30);
    check(targets.find(request) == second, "A cursor replay keeps its position and records");
    auto mismatch = request;
    mismatch["limit"] = 2;
    rejects("INVALID_CURSOR", "/cursor", [&] { targets.find(mismatch); });
    mismatch = request;
    mismatch["cursor"] = handle(first);
    rejects("INVALID_CURSOR", "/cursor", [&] { targets.find(mismatch); });
    CompactTargets foreign(doc);
    rejects("INVALID_CURSOR", "/cursor", [&] { foreign.find(request); });
    request["cursor"] = second["nextCursor"];
    const auto third = targets.find(request);
    check(targets.lookup(handle(third), false)(doc) == prefix,
          "Prefix matches rank after both exact matches");
    request["cursor"] = third["nextCursor"];
    const auto last = targets.find(request);
    check(targets.lookup(handle(last), false)(doc) == broad && !last.contains("nextCursor"),
          "Substring matches rank last with no empty continuation");
    now += std::chrono::seconds(30);
    rejects("INVALID_CURSOR", "/cursor", [&] { targets.find(request); });
    request.remove("cursor");
    request["cursor"] = targets.find(request)["nextCursor"];
    doc.move(prefix, {.1, 0, 0});
    rejects("INVALID_CURSOR", "/cursor", [&] { targets.find(request); });
}

void publicDispatch() {
    Document doc;
    addMarker(doc);
    auto backend = compactMcpBackend(doc, CompactMcpProfile::Inspect);
    auto call = [&](const QString &name, QJsonObject args) { return backend.compactCall(name, args); };
    const auto described = call("tools.describe", {{"name", "model.find"}});
    check(described["inputSchema"].isObject() && described["outputSchema"].isObject(),
          "The operation is visible in lazy tool discovery");
    check(call("model.find", {{"text", "marker"}})["total"] == 1, "Compact Find is callable");
    rejects("INVALID_CURSOR", "/cursor", [&] { call("model.find", {{"cursor", 1}}); });
    rejects("WRONG_DOCUMENT", "/documentId", [&] {
        call("model.find", {{"documentId", "00000000000000000000000000000000"}});
    });
    rejects("STALE_REVISION", "/expectedRevision", [&] {
        call("model.find", {{"expectedRevision", "0"}});
    });
    for (const auto *name : {"model.create", "model.draft_begin", "model.save",
                             "report.schedule", "unknown.tool"})
        rejects("PERMISSION_DENIED", "", [&] { call(name, {}); });
    rejects("PERMISSION_DENIED", "/query", [&] {
        call("model.inspect", {{"query", "selection.get"}});
    });
    rejects("PERMISSION_DENIED", "/arguments/request/filters/selection", [&] {
        const QJsonObject report{{"filters", QJsonObject{{"selection", false}}}};
        call("model.inspect", {{"query", "report.run"},
                               {"arguments", QJsonObject{{"request", report}}}});
    });
    rejects("INVALID_REQUEST", "/arguments", [&] {
        call("model.inspect", {{"query", "entity.describe"}});
    });
    rejects("INVALID_REQUEST", "/limit", [&] { call("model.find", {{"limit", 0}}); });
    backend.close();
    rejects("WRONG_DOCUMENT", "", [&] { call("model.find", {}); });
}

void dispatchCursorCapacity() {
    Document doc;
    addMarker(doc);
    doc.addFace({{{1, 1, 0}, {2, 1, 0}, {1, 2, 0}}}, "Other marker");
    auto backend = compactMcpBackend(doc, CompactMcpProfile::Inspect);
    const auto &call = backend.compactCall;
    const QJsonObject firstRequest{{"limit", 1}};
    const auto first = call("tools.search", firstRequest);
    const QJsonObject continuation{{"limit", 1}, {"cursor", first["nextCursor"]}};
    const auto second = call("tools.search", continuation);
    std::size_t cursors = 0;
    for (const auto *kind : {"", "query", "tool"}) {
        for (int limit = 1; limit <= 100 && cursors < compactCursorLimit; ++limit) {
            QJsonObject request{{"limit", limit}};
            if (*kind)
                request["kind"] = kind;
            auto page = *kind == '\0' && limit == 1 ? first : call("tools.search", request);
            while (page.contains("nextCursor")) {
                request["cursor"] = page["nextCursor"];
                if (++cursors == compactCursorLimit)
                    break;
                page = call("tools.search", request);
            }
        }
    }
    check(cursors == compactCursorLimit, "The test fills the connection cursor budget");
    rejects("LIMIT_EXCEEDED", "", [&] { call("tools.search", firstRequest); });
    rejects("LIMIT_EXCEEDED", "", [&] { call("model.find", firstRequest); });
    check(call("tools.search", continuation) == second, "Capacity refusal preserves existing cursors");
}

void expiredDraftDispatch() {
    QTemporaryDir directory;
    check(directory.isValid(), "Create the compact dispatch fixture directory");
    const auto output = directory.filePath("model.sketchyup");
    AutomationSession session({.output = output, .outcomes = directory.filePath("outcomes"),
                               .create = true});
    auto backend = compactMcpBackend(session.document(), CompactMcpProfile::Automate, &session);
    const auto &call = backend.compactCall;
    const auto before = call("model.summary", {});
    const auto savedBytes = [&] {
        QFile file(output);
        check(file.open(QIODevice::ReadOnly), "Read the launcher-created save destination");
        return file.readAll();
    };
    const auto outputBefore = savedBytes();
    const QJsonObject scope{{"documentId", before["documentId"]},
                            {"expectedRevision", before["revision"]}};
    rejects("PERMISSION_DENIED", "", [&] { call("model.save", scope); });

    auto shortScope = scope;
    shortScope["ttlSeconds"] = 1;
    const auto liveDraft = call("model.draft_begin", scope);
    const auto shortDraft = call("model.draft_begin", shortScope);
    std::this_thread::sleep_for(std::chrono::seconds(1));
    const QJsonObject expired{{"draftHandle", shortDraft["draftHandle"]}};
    const QJsonObject unchanged{{"evaluation", "not_started"}, {"draft", "unchanged"},
                                {"publication", "unchanged"}, {"outcome", "unchanged"}};
    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto error = rejects("TRANSACTION_EXPIRED", "/draftHandle", [&] {
            call("model.discard", expired);
        });
        check(error["effects"] == unchanged, "Expiry reports unchanged draft and publication effects");
    }
    check(call("model.discard", {{"draftHandle", liveDraft["draftHandle"]}})["status"] == "discarded",
          "Expiry refusal preserves the other active draft");
    check(call("model.summary", {}) == before && savedBytes() == outputBefore,
          "Expiry refusal preserves the model and save destination");
    backend.close();
}

void cursorBudgetAndReplySize() {
    Document doc;
    Edit edit{"Fixture reply size", {}};
    constexpr int count = 125;
    for (int i = 0; i <= count; ++i) {
        auto body = std::make_shared<Body>();
        body->id = doc.nextId() + i;
        body->kind = BodyKind::Group;
        body->name = std::string(256, '"');
        body->parent = i == 0 ? 0 : doc.nextId();
        edit.changes.push_back({body->id, nullptr, body});
    }
    doc.apply(std::move(edit), doc.revision());
    auto now = CompactTargets::Clock::time_point{};
    CompactTargets targets(doc, [&] { return now; });
    QJsonObject request{{"limit", 100}};
    rejects("LIMIT_EXCEEDED", "/cursor", [&] { targets.find(request, compactCursorLimit); });
    check(targets.activeCursors() == 0, "A failed page does not consume a cursor slot");
    const auto first = targets.find(request, compactCursorLimit - 1);
    const auto rows = first["items"].toArray().size();
    check(rows > 0 && rows < 100 && first.contains("nextCursor"),
          "Escaped candidate names can reach the reply byte cap before the row limit");
    const auto bytes = QJsonDocument(first).toJson(QJsonDocument::Compact);
    const auto rpcResult = QJsonDocument(QJsonObject{
        {"structuredContent", first},
        {"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", QString::fromUtf8(bytes)}}}},
        {"isError", false}}).toJson(QJsonDocument::Compact);
    check(rpcResult.size() < 128 * 1024, "Both wire representations fit in the byte cap");
    request["cursor"] = first["nextCursor"];
    const auto next = targets.find(request);
    check(targets.lookup(handle(next), false)(doc) == doc.bodies().begin()->first + rows,
          "The next page starts with the candidate that did not fit");
}

void largeHierarchy() {
    constexpr int count = 32100;
    Document doc;
    Edit edit{"Fixture hierarchy", {}};
    edit.changes.reserve(count);
    for (int i = 0; i < count; ++i) {
        auto body = std::make_shared<Body>();
        body->id = doc.nextId() + i;
        body->kind = BodyKind::Group;
        body->name = i == 0 ? "Wing" : "Room";
        body->parent = i == 0 ? 0 : doc.nextId() + ((i - 1) / 4);
        edit.changes.push_back({body->id, nullptr, body});
    }
    doc.apply(std::move(edit), doc.revision());
    auto backend = compactMcpBackend(doc, CompactMcpProfile::Inspect);
    const auto start = CompactTargets::Clock::now();
    const auto page = backend.compactCall("model.find", {{"text", "room"}, {"limit", 5}});
    const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
                                  CompactTargets::Clock::now() - start)
                                  .count();
    check(page["total"] == count - 1 && page["items"].toArray().size() == 5 &&
              !page["nextCursor"].toString().isEmpty(),
          "Large traversal reports complete ambiguity and returns bounded pages");
    rejects("LIMIT_EXCEEDED", "/subtreeHandle", [&] {
        backend.compactCall("model.find",
                            {{"frame", QJsonObject{{"space", "world"}}},
                             {"bounds", QJsonObject{{"minimum", QJsonArray{0, 0, 0}},
                                                    {"maximum", QJsonArray{1, 1, 1}}}}});
    });
    std::cout << "Find ranked " << count - 1 << " matches in a " << count
              << "-body hierarchy in " << milliseconds << " ms\n";
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        nestedRoom(0);
        nestedRoom(9);
        paging();
        publicDispatch();
        dispatchCursorCapacity();
        expiredDraftDispatch();
        cursorBudgetAndReplySize();
        largeHierarchy();
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
