#include "architecture_fixture.hpp"
#include "automation/compact_drafts.hpp"
#include "automation/compact_targets.hpp"
#include "automation/native_proposal.hpp"
#include "automation/session.hpp"
#include "core/groups.hpp"
#include "core/placement_layout.hpp"
#include "io/document_io.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <algorithm>
#include <iostream>

using namespace sketchy;
using namespace sketchy::architecture_test;

namespace {
QString documentId(const Document &doc) { return QString::fromStdString(doc.identity()); }

Id named(const Document &doc, const char *name) {
    const auto found = std::ranges::find_if(doc.bodies(), [&](const auto &entry) {
        return entry.second->name == name;
    });
    check(found != doc.bodies().end(), std::string("Missing fixture body ") + name);
    return found->first;
}

QJsonObject target(CompactTargets &targets, const char *name) {
    const auto found = targets.find({{"text", name}});
    const auto items = found["items"].toArray();
    check(found["matchStatus"] == "unique" && items.size() == 1,
          std::string("Expected one discoverable target for ") + name);
    const auto token = items.first().toObject()["targetHandle"].toString();
    check(token.startsWith("t_"), "Discovery issued an opaque target");
    return {{"targetHandle", token}};
}

CompactDraftTargetLookup lookup(CompactTargets &targets) {
    return [&](const QString &token, CompactTargetKind kind, const QString &, int) {
        return targets.lookup(token, kind);
    };
}

QJsonObject step(const char *stepId, QJsonObject input) {
    return {{"stepId", stepId}, {"input", std::move(input)}};
}

QJsonObject slide(CompactTargets &targets) {
    return {{"command", "wall.slide"}, {"wall", target(targets, dividerName)}, {"distance", -1}};
}

QJsonObject opening(CompactTargets &targets, double width = 4) {
    return {{"command", "wall.opening.set"}, {"wall", target(targets, dividerName)},
            {"placement", target(targets, doorName)}, {"side", "right"}, {"kind", "door"},
            {"station", 1.5}, {"sill", 0}, {"width", width}, {"height", 2.1}};
}

QJsonObject layout(CompactTargets &targets, const char *frame = nullptr) {
    const auto start = target(targets, furniture[0].name);
    const auto middle = target(targets, furniture[1].name);
    const auto end = target(targets, furniture[2].name);
    return {{"command", "layout.distribute"}, {"placements", QJsonArray{start, middle, end}},
            {"frame", frame ? QJsonValue(target(targets, frame)) : QJsonValue("world")},
            {"axis", "x"}, {"start", start}, {"end", end}};
}

template <typename Call>
void stepRefused(Call call, const char *code, const char *path, bool started) {
    try {
        call();
    } catch (const CompactStepError &error) {
        check(error.code() == code, error.what());
        check(error.path() == path && error.evaluationStarted() == started,
              ("Unexpected compact step path or evaluation state at " + error.path()).toStdString());
        return;
    }
    throw std::runtime_error("Expected compact step refusal");
}

void checkLayout(const Document &before, const Document &after) {
    for (std::size_t i : {0u, 2u}) {
        const Id id = named(before, furniture[i].name);
        check(before.worldTransform(id) == after.worldTransform(id), "The layout end stayed fixed");
    }
    const auto center = after.worldTransform(named(after, furniture[1].name)).point({});
    near(center.x, 1.625, "The interior placement has .375 m clearance at both ends");
    near(center.y, furnitureY, "Distribution preserves the other axis");
}

void checkSlide(const Document &before, const Document &after) {
    const Id divider = named(before, dividerName);
    const auto &graph = *after.wallGraph();
    const auto &wall = graph.walls.at(divider);
    near(std::get<WallTeeNode>(graph.nodes.at(wall.start)).station, 5, "South tee slid to station 5");
    near(std::get<WallTeeNode>(graph.nodes.at(wall.end)).station, 5, "North tee slid to station 5");
    for (const char *name : {doorName, windowName}) {
        const auto id = named(before, name);
        check(before.worldTransform(id) != after.worldTransform(id),
              "Each bound opening moves with the divider");
        near(graph.openings.at(id).station, before.wallGraph()->openings.at(id).station,
             "Each wall opening keeps its driven station");
    }
}

void canonicalGroupLayout(Document doc) {
    std::array<Id, furniture.size()> groups;
    for (std::size_t i = 0; i < groups.size(); ++i) {
        const auto id = named(doc, furniture[i].name);
        renameEntity(doc, id, "Furniture geometry");
        groups[i] = createGroup(doc, {id}, furniture[i].name);
    }
    constexpr auto frameName = "Furniture Frame";
    const auto frame = createGroup(doc, {groups.begin(), groups.end()}, frameName);
    CompactTargets targets(doc);
    auto proposal = doc.readSnapshot();
    const auto input = layout(targets, frameName);
    const auto batch = compileCompactSteps({}, {step("group_layout", input)}, CompactStepClass::Modify);
    std::set<Id> scoped;
    QJsonArray commands;
    executeCompactBatch(proposal, {{"apiVersion", 1}, {"documentId", documentId(doc)},
                                   {"expectedRevision", QString::number(doc.revision())}},
                        batch,
                        [&](const QString &token, CompactTargetKind kind, const Document &candidate,
                            qsizetype) { return targets.lookup(token, kind)(candidate); },
                        commands,
                        [&](const Document &, Id id, qsizetype) { scoped.insert(id); });
    const auto command = commands.first().toObject();
    check(command["frame"] == QString::number(frame) && command["start"] == QString::number(groups[0]) &&
              command["end"] == QString::number(groups[2]) &&
              command["placements"] == QJsonArray{QString::number(groups[0]),
                                                 QString::number(groups[1]),
                                                 QString::number(groups[2])},
          "Canonical commands contain every resolved placement and the local frame");
    auto native = doc.readSnapshot();
    distributePlacements(native, {groups.begin(), groups.end()}, {frame, LayoutAxis::X},
                         groups.front(), groups.back());
    for (const auto id : groups)
        check(native.worldTransform(id) == proposal.worldTransform(id),
              "Compact layout materializes the same geometry as native layout");
    check(scoped.contains(frame) && scoped.contains(groups.front()) && scoped.contains(groups.back()),
          "The fixed frame and both anchors are in scope");
    const auto member = std::ranges::find_if(doc.bodies(), [&](const auto &entry) {
        return entry.second->parent == groups[1];
    });
    check(member != doc.bodies().end() && scoped.contains(member->first),
          "The moving group's implicit geometry is in scope");
}

void automate(Document doc) {
    QTemporaryDir temporary;
    check(temporary.isValid(), "An Automate test outcome directory is available");
    const auto file = temporary.filePath("architecture.sketchyup");
    saveDocument(doc, file);
    AutomationSession session({file, {}, temporary.filePath("outcomes")});
    const auto &live = session.document();
    CompactTargets targets(live);
    CompactDrafts drafts(session, false, lookup(targets));
    const auto draft = drafts.call("model.draft_begin",
                                   {{"documentId", documentId(live)},
                                    {"expectedRevision", QString::number(live.revision())}});
    const auto handle = draft["draftHandle"].toString();
    const auto args = [&](int version, const char *operation, QJsonArray steps) {
        return QJsonObject{{"draftHandle", handle}, {"expectedVersion", version},
                           {"operationId", operation}, {"steps", steps}};
    };
    const auto rev = live.revision();
    const auto slideArgs = args(0, "slide", {step("slide", slide(targets))});
    check(drafts.call("model.modify", slideArgs)["stageVersion"] == 1, "Automate stages a wall slide");
    checkSlide(live, drafts.snapshot(handle, 1));

    try {
        drafts.call("model.modify", args(1, "opening", {step("opening", opening(targets))}));
        throw std::runtime_error("Expected Automate to refuse a blocked opening width");
    } catch (const CompactDraftError &error) {
        const auto reply = error.response();
        check(reply["code"] == "WALL_RULE_CLEARANCE" && reply["path"] == "/steps/0/input/width" &&
                  reply["effects"].toObject()["evaluation"] == "started",
              "Blocked opening reports an actionable, evaluated width refusal");
    }
    checkSlide(live, drafts.snapshot(handle, 1));
    const auto layoutArgs = args(1, "layout", {step("layout", layout(targets)),
                                                step("resize", opening(targets, 1.0))});
    check(drafts.call("model.modify", layoutArgs)["stageVersion"] == 2,
          "Automate appends layout after the refused width");
    check(drafts.call("model.modify", layoutArgs)["replayed"] == true,
          "An exact multi-target Automate retry returns its original receipt");
    check(drafts.call("model.modify", slideArgs)["currentVersion"] == 2,
          "Replaying the earlier slide preserves the cumulative stage version");
    const auto &candidate = drafts.snapshot(handle, 2);
    checkSlide(live, candidate);
    checkLayout(live, candidate);
    check(live.revision() == rev, "Staging and replay leave the live document unchanged");

    const auto baseline = live.readSnapshot();
    const auto preview = drafts.call("model.preview", {{"draftHandle", handle}, {"expectedVersion", 2}});
    const auto commit = drafts.call("model.commit", {{"documentId", documentId(live)}, {"epoch", "1"},
                                                     {"requestId", preview["requestId"]},
                                                     {"payloadHash", preview["payloadHash"]}});
    check(commit["status"] == "committed" && live.revision() == rev + 1,
          "Automate commits the canonical commands in one revision");
    checkSlide(baseline, live);
    checkLayout(baseline, live);
    near(live.wallGraph()->openings.at(named(live, doorName)).width, 1.0,
         "Automate commits the corrected door width with the slide and layout");
}

void nativePropose(Document doc) {
    QTemporaryDir temporary;
    check(temporary.isValid(), "A native proposal test outcome directory is available");
    CompactTargets targets(doc);
    NativeProposalService host(doc, temporary.path());
    const auto window = named(doc, windowName);
    Id forbidden = named(doc, southName);
    const auto scope = [&](const Document &, Id id, qsizetype) {
        if (id == forbidden)
            throw InspectionError("PERMISSION_DENIED", "Target is outside the test grant.");
    };
    const auto listener = host.startListener({{"wall.slide", "wall.opening.set", "layout.distribute"},
                                              {scope, false, false, {}, {}}});
    const auto client = host.connect(listener);
    const auto handle = host.begin(client, documentId(doc), doc.revision())["draftHandle"].toString();
    const auto append = [&](int version, const char *operation, QJsonArray steps) {
        return host.append(client, handle, version, operation, CompactStepClass::Modify,
                           steps, lookup(targets));
    };
    const auto slideStep = step("slide", slide(targets));
    stepRefused([&] { append(0, "slide", {slideStep}); },
                "PERMISSION_DENIED", "/steps/0/input/wall", false);
    forbidden = window;
    stepRefused([&] { append(0, "slide", {slideStep}); },
                "PERMISSION_DENIED", "/steps/0/input/wall", true);
    forbidden = 0;
    auto badWall = slide(targets);
    badWall["wall"] = target(targets, doorName);
    stepRefused([&] { append(0, "slide", {step("slide", badWall)}); },
                "CONTEXT_MISMATCH", "/steps/0/input/wall", false);
    badWall["wall"] = QString::number(named(doc, dividerName));
    stepRefused([&] { append(0, "slide", {step("slide", badWall)}); },
                "INVALID_REQUEST", "/steps/0/input/wall", false);
    check(host.describe(client, handle, 0)["commandCount"] == 0,
          "Denied explicit and implicit targets leave an empty native draft");

    check(append(0, "slide", {slideStep})["stageVersion"] == 1, "Native Propose stages the wall slide");
    stepRefused([&] { append(1, "width", {step("width", opening(targets))}); },
                "WALL_RULE_CLEARANCE", "/steps/0/input/width", true);
    auto distribution = layout(targets);
    auto raw = distribution["placements"].toArray();
    raw[1] = QString::number(named(doc, furniture[1].name));
    distribution["placements"] = raw;
    stepRefused([&] { append(1, "layout", {step("layout", distribution)}); },
                "INVALID_REQUEST", "/steps/0/input/placements/1", false);
    const QJsonArray finish{step("layout", layout(targets)), step("resize", opening(targets, 1.0))};
    check(append(1, "layout", finish)["stageVersion"] == 2, "Native Propose stages distribution and resize");
    check(append(1, "layout", finish)["replayed"] == true,
          "An exact multi-target native retry returns its original receipt");
    const auto &candidate = host.snapshot(client, handle, 2);
    checkSlide(doc, candidate);
    checkLayout(doc, candidate);
    const auto baseline = doc.readSnapshot();
    check(host.preview(client, handle, 2)["status"] == "pending" && doc.revision() == baseline.revision(),
          "Native preview leaves the draft pending for review");
    check(host.apply(host.review()->pair)["status"] == "committed",
          "Native Apply publishes the reviewed command sequence");
    check(doc.revision() == baseline.revision() + 1, "Native Apply uses one revision");
    checkSlide(baseline, doc);
    checkLayout(baseline, doc);
    near(doc.wallGraph()->openings.at(named(doc, doorName)).width, 1.0,
         "Native Apply publishes the corrected door width");
}

void lockedTargets(Document doc, bool carrier) {
    const auto locked = named(doc, carrier ? southName : doorName);
    setEntityState(doc, locked, {}, true);
    setEntityState(doc, named(doc, furniture[1].name), {}, true);
    QTemporaryDir temporary;
    check(temporary.isValid(), "Temporary outcomes directory for lock checks");
    const auto file = temporary.filePath("locked.sketchyup");
    saveDocument(doc, file);
    AutomationSession session({file, {}, temporary.filePath("file")});
    const auto &live = session.document();
    CompactTargets fileTargets(live);
    CompactDrafts drafts(session, false, lookup(fileTargets));
    const auto draft = drafts.call("model.draft_begin",
                                   {{"documentId", documentId(live)},
                                    {"expectedRevision", QString::number(live.revision())}});
    const auto refuse = [&](const QJsonObject &input, const char *field) {
        try {
            drafts.call("model.modify", {{"draftHandle", draft["draftHandle"]}, {"expectedVersion", 0},
                                          {"operationId", "locked"}, {"steps", QJsonArray{step("try", input)}}});
            throw std::runtime_error("Expected a lock refusal");
        } catch (const CompactDraftError &error) {
            const auto reply = error.response();
            check(reply["code"] == "LOCKED_ENTITY" && reply["path"] == field &&
                      reply["effects"].toObject()["draft"] == "unchanged",
                  "Automate distinguishes a lock from a geometric constraint");
        }
    };
    refuse(slide(fileTargets), "/steps/0/input/wall");
    if (!carrier) {
        refuse(opening(fileTargets, 1.0), "/steps/0/input/placement");
        refuse(layout(fileTargets), "/steps/0/input/placements/1");
    }

    NativeProposalService host(doc, temporary.filePath("desktop"));
    CompactTargets targets(doc);
    const auto listener = host.startListener({{"wall.slide"}, {}});
    const auto client = host.connect(listener);
    const auto handle = host.begin(client, documentId(doc), doc.revision())["draftHandle"].toString();
    const auto slideStep = step("slide", slide(targets));
    stepRefused([&] {
        host.append(client, handle, 0, "slide", CompactStepClass::Modify, {slideStep}, lookup(targets));
    }, "LOCKED_ENTITY", "/steps/0/input/wall", !carrier);
    check(host.describe(client, handle, 0)["commandCount"] == 0,
          "A locked opening or carrier leaves the proposal untouched");
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        check(app.arguments().size() == 2, "Pass the source tree to locate authored assemblies");
        const auto source = app.arguments()[1];
        canonicalGroupLayout(createFixture(source));
        automate(createFixture(source));
        nativePropose(createFixture(source));
        lockedTargets(createFixture(source), false);
        lockedTargets(createFixture(source), true);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
