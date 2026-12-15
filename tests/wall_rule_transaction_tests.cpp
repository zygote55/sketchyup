#include "automation/commands.hpp"
#include "automation/transaction_coordinator.hpp"
#include "core/wall_commands.hpp"
#include "wall_opening_fixture.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cmath>
#include <csignal>
#include <iostream>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>

using namespace sketchy;

namespace {
void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

QJsonObject batch(const Document &doc, const QJsonArray &commands) {
    return {{"apiVersion", 1},
            {"documentId", QString::fromStdString(doc.identity())},
            {"expectedRevision", QString::number(doc.revision())},
            {"commands", commands},
            {"history", QJsonObject{{"label", "Set wall opening rules"}, {"taskId", "wall-rules"}}}};
}

struct Fixture {
    Document source;
    Id wall = createWall(source, WallPointNode{0, 0}, WallPointNode{12, 0}, .2);
    test::WallOpeningFixture openings = test::createWallOpeningFixture(source);

    Fixture() {
        setWallOpening(source, openings.door,
                       {wall, WallSide::Right, WallOpeningKind::Door, 2, 0, .9, 2.1});
        setWallOpening(source, openings.window,
                       {wall, WallSide::Left, WallOpeningKind::Window, 6, .8, 1, 1.2});
        setWallOpening(source, openings.sibling,
                       {wall, WallSide::Left, WallOpeningKind::Door, 9.5, 0, .9, 2.1});
        setWallRule(source, openings.door, WallFixedOffset{wall, WallRuleAnchor::Start, 0, 2});
    }

    QJsonObject fixed() const {
        return {{"command", "wall.rule.fixed"}, {"wall", QString::number(wall)},
                {"placement", QString::number(openings.sibling)}, {"anchor", "opening"},
                {"driver", QString::number(openings.window)}, {"offset", 3.2}};
    }

    QJsonObject spacing() const {
        return {{"command", "wall.rule.spacing"}, {"wall", QString::number(wall)},
                {"members", QJsonArray{QString::number(openings.door), QString::number(openings.window)}},
                {"startMargin", .25}, {"endMargin", 2}};
    }

    QJsonObject release() const {
        return {{"command", "wall.rule.release"}, {"rule", QString::number(openings.door)}};
    }

    QJsonObject moveEnd() const {
        return {{"command", "wall.move_node"}, {"node", QString::number(source.wallGraph()->walls.at(wall).end)},
                {"position", QJsonObject{{"x", 14}, {"y", 0}}}};
    }
};

void refuses(const Document &base, const QJsonArray &commands, std::string_view reason) {
    Document document = base;
    try {
        executeBatch(document, batch(document, commands));
    } catch (const std::runtime_error &error) {
        if (std::string_view(error.what()).find(reason) == std::string_view::npos)
            throw;
        check(encodeContainer(document) == encodeContainer(base) && document.history().total == 0,
              "A refused batch must preserve model, revision, allocators and history");
        return;
    }
    throw std::runtime_error("Expected wall rule batch refusal");
}

void checkRefusals(const Fixture &fixture, const Document &base) {
    const auto fixed = fixture.fixed();
    const auto spacing = fixture.spacing();
    const auto release = fixture.release();
    auto invalid = fixed;
    invalid.remove("driver");
    refuses(base, {invalid}, "canonical string ID");
    invalid = fixed;
    invalid["anchor"] = "start";
    refuses(base, {invalid}, "forbid an opening driver");
    invalid = fixed;
    invalid["driver"] = "01";
    refuses(base, {invalid}, "canonical string ID");
    invalid = fixed;
    invalid["placement"] = 1;
    refuses(base, {invalid}, "canonical string ID");
    invalid = spacing;
    invalid["members"] = QJsonArray{QString::number(fixture.openings.door)};
    refuses(base, {invalid}, "member count");
    invalid = spacing;
    invalid["members"] = QJsonArray{QString::number(fixture.openings.door),
                                    QString::number(fixture.openings.door)};
    refuses(base, {release, invalid}, "WALL_RULE_CONFLICT");
    invalid = spacing;
    invalid["startMargin"] = -1;
    refuses(base, {release, invalid}, "WALL_RULE_CLEARANCE");
    invalid = fixed;
    invalid["offset"] = 100;
    refuses(base, {release, spacing, invalid}, "WALL_RULE_CLEARANCE");
    invalid = release;
    invalid["rule"] = QString::number(fixture.openings.window);
    refuses(base, {release, spacing, invalid}, "WALL_RULE_REFERENCE");

    const auto placement = fixture.openings.door;
    const auto definition = base.instances().at(placement)->definition;
    for (const auto &command : {fixed, spacing, release}) {
        refuses(base, {QJsonObject{{"command", "component.edit"},
                                   {"definition", QString::number(definition)},
                                   {"commands", QJsonArray{command}}}},
                "document root");
        refuses(base, {QJsonObject{{"command", "component.edit_instance"},
                                   {"body", QString::number(placement)},
                                   {"commands", QJsonArray{command}}}},
                "Instance edit requires ordinary scoped");
    }
}

void checkModel(const Document &actual, const Document &expected) {
    check(actual.wallGraph() == expected.wallGraph() && actual.bodies().size() == expected.bodies().size() &&
              actual.nextWallNodeId() == expected.nextWallNodeId(),
          "Rule transaction must preserve the expected wall graph and body set");
    for (const auto &[id, body] : expected.bodies()) {
        auto withFloor = *body;
        const auto &stored = *actual.bodies().at(id);
        check(stored.surface.nextId >= withFloor.surface.nextId &&
                  stored.topology.nextId >= withFloor.topology.nextId,
              "Undo and redo must keep the allocator high-water marks");
        withFloor.surface.nextId = stored.surface.nextId;
        withFloor.topology.nextId = stored.topology.nextId;
        check(stored == withFloor, "Rule transaction must restore the expected solids and placements");
    }
}

void crashAfterCommit(const Document &base, const QJsonArray &commands, const QString &root) {
    const auto child = ::fork();
    check(child >= 0, "Fork wall rule transaction coordinator");
    if (child == 0) {
        bool committing = false;
        try {
            TransactionCoordinator::Options options;
            options.fault = [&](auto phase) {
                if (committing && phase == OutcomeStore::Phase::AfterDirectorySync)
                    ::kill(::getpid(), SIGKILL);
            };
            TransactionCoordinator actor(base, root, options);
            const auto prepared = actor.prepare(batch(actor.document(), commands));
            committing = true;
            actor.commit(prepared["requestId"].toString(), prepared["payloadHash"].toString());
        } catch (...) {
            ::_exit(2);
        }
        ::_exit(3);
    }
    int status = 0;
    check(::waitpid(child, &status, 0) == child && WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL,
          "Wall rule transaction must reach the injected crash after durable checkpoint replacement");
}

void checkTransaction(const Fixture &fixture, const Document &base, const QString &root) {
    const auto [door, window, sibling] = fixture.openings;
    const QJsonArray commands{fixture.release(), fixture.spacing(), fixture.fixed(), fixture.moveEnd()};
    TransactionCoordinator actor(base, root + "/normal");
    const auto prepared = actor.prepare(batch(actor.document(), commands));
    const auto requestId = prepared["requestId"].toString();
    const auto hash = prepared["payloadHash"].toString();
    const auto preview = actor.previewEdit(requestId, hash);
    const auto &candidate = preview->snapshot();
    const auto &graph = *candidate.wallGraph();
    const double gap = (14 - .25 - 2 - .9 - 1) / 3;
    const double first = .25 + gap + .9 / 2;
    const double second = .25 + 2 * gap + .9 + .5;
    check(encodeContainer(actor.document()) == encodeContainer(base) &&
              actor.document().history().total == 0 && actor.status(requestId, hash)["status"] == "pending",
          "Prepare must keep rule, wall and placement changes private");
    check(graph.rules.size() == 2 &&
              std::get<WallEqualSpacing>(graph.rules.at(door)) ==
                  WallEqualSpacing{fixture.wall, {door, window}, .25, 2} &&
              std::get<WallFixedOffset>(graph.rules.at(sibling)) ==
                  WallFixedOffset{fixture.wall, WallRuleAnchor::Opening, window, 3.2} &&
              std::abs(graph.openings.at(door).station - first) <= tolerance &&
              std::abs(graph.openings.at(window).station - second) <= tolerance &&
              std::abs(graph.openings.at(sibling).station - second - 3.2) <= tolerance,
          "Prepare must solve both rules against the changed host and ordered members");

    const auto receipt = actor.commit(requestId, hash);
    const auto committed = encodeContainer(actor.document());
    const auto mappings = receipt["result"].toObject()["mappings"].toObject();
    check(receipt["status"] == "committed" && committed == encodeContainer(candidate) &&
              actor.document().revision() == base.revision() + 1 && actor.document().history().total == 1 &&
              mappings.contains(QString::number(fixture.wall)) && mappings.contains(QString::number(door)) &&
              mappings.contains(QString::number(window)) && mappings.contains(QString::number(sibling)),
          "Commit must publish the prepared graph, projected wall and all driven placements in one edit");

    const auto recoverRoot = root + "/recover";
    crashAfterCommit(base, commands, recoverRoot);
    TransactionCoordinator::Options options;
    options.mode = TransactionCoordinator::OpenMode::RecoverLatest;
    TransactionCoordinator recovered(base, recoverRoot, options);
    const auto recoveredReceipt = recovered.status(requestId, hash);
    check(encodeContainer(recovered.document()) == committed &&
              recovered.document().history().total == 1 &&
              recovered.document().history().entries.front().metadata.taskId == "wall-rules" &&
              recoveredReceipt["status"] == "committed" && recoveredReceipt["result"] == receipt["result"] &&
              recovered.commit(requestId, hash) == recoveredReceipt,
          "Recovery must restore the committed rules, durable receipt and single undo item");
    recovered.edit([](Document &doc) { doc.undo(); });
    checkModel(recovered.document(), base);
    recovered.edit([](Document &doc) { doc.redo(); });
    checkModel(recovered.document(), candidate);
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        QTemporaryDir files;
        check(files.isValid(), "Create wall rule transaction test directory");
        const Fixture fixture;
        const auto base = decodeContainer(encodeContainer(fixture.source));
        checkRefusals(fixture, base);
        checkTransaction(fixture, base, files.path());
        std::cout << "Wall rule batch validation, durable recovery and undo passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
